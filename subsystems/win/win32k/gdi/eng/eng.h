#pragma once

extern const BYTE gajRop2ToRop3[16];

NTSTATUS
NTAPI
InitSafeSemaphoreImpl(VOID);

VOID
NTAPI
FreeSafeSemaphoreImpl(VOID);

#define MIX_TO_ROP4(mix) \
    (((ULONG)gajRop2ToRop3[((mix) - 1) & 0xF]) | \
     ((ULONG)gajRop2ToRop3[(((mix) >> 8) - 1) & 0xF] << 8))

/* Copied from winddi.h, where it is only for vista+ */
_Acquires_lock_(_Global_critical_region_)
_Requires_lock_not_held_(*hsem)
_Acquires_shared_lock_(*hsem)
ENGAPI
VOID
NTAPI
EngAcquireSemaphoreShared(
    _Inout_ HSEMAPHORE hsem);

BOOL
APIENTRY
IntEngMaskBlt(
    _Inout_ SURFOBJ *psoDest,
    _In_ SURFOBJ *psoMask,
    _In_ CLIPOBJ *pco,
    _In_ XLATEOBJ *pxloDest,
    _In_ XLATEOBJ *pxloSource,
    _In_ RECTL *prclDest,
    _In_ POINTL *pptlMask,
    _In_ BRUSHOBJ *pbo,
    _In_ POINTL *pptlBrushOrg,
    _In_ BOOL bSubpixel,
    _In_ BOOL bStandardSmoothing);

/* One glyph of a text run: its coverage from the top left pixel of the destination on */
typedef struct _ENG_GLYPH_MASK
{
    const BYTE *pjMask;
    LONG lDelta;
    RECTL rclDest;
} ENG_GLYPH_MASK, *PENG_GLYPH_MASK;

#define TEXT_BLEND_CACHE_SIZE 256

typedef struct _TEXT_BLEND_CACHE_ENTRY
{
    ULONG Pixel;
    ULONG Alphas;
    ULONG Color;
} TEXT_BLEND_CACHE_ENTRY, *PTEXT_BLEND_CACHE_ENTRY;

/* Blended colors of the last text color, for a caller that serializes its use */
typedef struct _TEXT_BLEND_CACHE
{
    ULONG aulKey[7];
    TEXT_BLEND_CACHE_ENTRY aEntry[TEXT_BLEND_CACHE_SIZE];
} TEXT_BLEND_CACHE, *PTEXT_BLEND_CACHE;

BOOL
APIENTRY
IntEngMaskBltGlyphs(
    _Inout_ SURFOBJ *psoDest,
    _In_reads_(cGlyphs) const ENG_GLYPH_MASK *pGlyphs,
    _In_ ULONG cGlyphs,
    _In_opt_ CLIPOBJ *pco,
    _In_ XLATEOBJ *pxloDest,
    _In_ XLATEOBJ *pxloSource,
    _In_ BRUSHOBJ *pbo,
    _In_ BOOL bSubpixel,
    _In_ BOOL bStandardSmoothing,
    _Inout_opt_ PTEXT_BLEND_CACHE Cache);

VOID
FASTCALL
IntEngWindowChanged(
    _In_ struct _WND *Window,
    _In_ FLONG flChanged);

ULONGLONG
APIENTRY
EngGetTickCount(
    VOID);

#define EngGetTickCount32() (ULONG)EngGetTickCount()

FORCEINLINE
ULONG_PTR
EngUserZeroBits(VOID)
{
#ifdef _WIN64
    if (PsGetCurrentProcessWow64Process() != NULL)
        return MAXLONG;
#endif
    return 0;
}

HANDLE
APIENTRY
EngSecureMemForRead(
    PVOID Address,
    ULONG Length);

VOID
DecompressBitmap(
    SIZEL Size,
    BYTE *CompressedBits,
    BYTE *UncompressedBits,
    LONG Delta,
    ULONG iFormat,
    ULONG cjSizeImage);
