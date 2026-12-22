/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Glyph strings handed to display drivers through DrvTextOut
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef enum _ENGP_TEXT_GLYPHS
{
    EngpTextGlyphsGdi,
    EngpTextGlyphsMono,
    EngpTextGlyphsGray16
} ENGP_TEXT_GLYPHS;

typedef struct _ESTROBJ
{
    STROBJ StrObj;
    FONTOBJ FontObj;
    BOOLEAN bEnumerated;
    BOOLEAN bFinalized;
    FIX fxCharacterExtra;
    FIX fxBreakExtra;
    DWORD dwCodePage;
    ULONG cGlyphsMax;
    ULONG cxMaxBitmap;
    ULONG cyMaxBitmap;
    ULONG cjMaxGlyph;
    PGLYPHPOS pgp;
    GLYPHDATA *pgd;
    PBYTE pjBits;
    SIZE_T cjBits;
    SIZE_T cjBitsUsed;
} ESTROBJ, *PESTROBJ;

FORCEINLINE
ENGP_TEXT_GLYPHS
EngpSelectTextGlyphs(
    _In_ BOOLEAN DriverTextOut,
    _In_ BOOLEAN Monochrome,
    _In_ BOOLEAN StandardGray,
    _In_ FLONG flGraphicsCaps)
{
    if (!DriverTextOut)
        return EngpTextGlyphsGdi;
    if (Monochrome)
        return EngpTextGlyphsMono;
    if (StandardGray && (flGraphicsCaps & GCAPS_GRAY16))
        return EngpTextGlyphsGray16;
    return EngpTextGlyphsGdi;
}

FORCEINLINE
ULONG
EngpGlyphRowBytes(
    _In_ ULONG cx,
    _In_ BOOLEAN Gray16)
{
    return Gray16 ? (cx + 1) / 2 : (cx + 7) / 8;
}

FORCEINLINE
SIZE_T
EngpGlyphBitsSize(
    _In_ ULONG cx,
    _In_ ULONG cy,
    _In_ BOOLEAN Gray16)
{
    SIZE_T cj = FIELD_OFFSET(GLYPHBITS, aj) + (SIZE_T)EngpGlyphRowBytes(cx, Gray16) * cy;

    return (cj + sizeof(DWORD) - 1) & ~(SIZE_T)(sizeof(DWORD) - 1);
}

BOOL
NTAPI
ESTROBJ_bInit(
    _Out_ PESTROBJ pestro,
    _In_ ULONG cGlyphsMax,
    _In_ FLONG flFontType,
    _In_ DWORD dwCodePage,
    _In_ SIZE sizLogResPpi);

BOOL
NTAPI
ESTROBJ_bAddGlyph(
    _Inout_ PESTROBJ pestro,
    _In_reads_bytes_(lPitch * cy) const BYTE *pjCoverage,
    _In_ LONG lPitch,
    _In_ ULONG cx,
    _In_ ULONG cy,
    _In_ POINTL ptlOrigin,
    _In_ POINTL ptlPosition,
    _In_ POINTQF ptqAdvance);

BOOL
NTAPI
ESTROBJ_bAddGlyphPart(
    _Inout_ PESTROBJ pestro,
    _In_reads_bytes_(lPitch * cy) const BYTE *pjCoverage,
    _In_ LONG lPitch,
    _In_ ULONG cx,
    _In_ ULONG cy,
    _In_ const RECTL *prclPart,
    _In_ POINTL ptlOrigin,
    _In_ POINTL ptlPosition,
    _In_ POINTQF ptqAdvance);

VOID
NTAPI
ESTROBJ_vFinalize(
    _Inout_ PESTROBJ pestro);

VOID
NTAPI
ESTROBJ_vCleanup(
    _Inout_ PESTROBJ pestro);

BOOL
APIENTRY
IntEngTextOut(
    _Inout_ SURFOBJ *pso,
    _In_ PESTROBJ pestro,
    _In_opt_ CLIPOBJ *pco,
    _In_ BRUSHOBJ *pboFore,
    _In_ BRUSHOBJ *pboOpaque,
    _In_ POINTL *pptlOrg);
