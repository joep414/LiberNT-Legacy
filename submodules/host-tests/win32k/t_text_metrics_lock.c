/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Text metrics are those of the selected font although other threads size the same face
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TRUE 1
#define FALSE 0
#define FASTCALL
#define NTAPI
#define APIENTRY
#define _In_
#define _Out_opt_
#define ASSERT(x) do { if (!(x)) { printf("ASSERT %s failed\n", #x); exit(1); } } while (0)
#define ASSERT_FREETYPE_LOCK_HELD() ASSERT(Held)
#define ASSERT_FREETYPE_LOCK_NOT_HELD() ASSERT(!Held)
#define IntLockFreeType() do { ASSERT(!Held); Held = TRUE; } while (0)
#define IntUnLockFreeType() do { ASSERT(Held); Held = FALSE; OtherThread(); } while (0)
#define DPRINT(...)
#define DPRINT1(...)
#define NT_SUCCESS(Status) ((Status) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INTERNAL_ERROR ((NTSTATUS)0xC00000E5)
#define STATUS_INVALID_HANDLE ((NTSTATUS)0xC0000008)
#define ERROR_INVALID_HANDLE 6
#define ERROR_NOT_ENOUGH_MEMORY 8
#define ERROR_INVALID_PARAMETER 87
#define ERROR_INSUFFICIENT_BUFFER 122
#define FO_TYPE_TRUETYPE 4
#define GDITAG_TEXT 0
#define PagedPool 0
#define EXCEPTION_EXECUTE_HANDLER 1
#define ft_sfnt_os2 2
#define ft_sfnt_hhea 3
#define FT_IS_SCALABLE(Face) TRUE
#define EMUBOLD_NEEDED(Original, Request) FALSE
#define RtlZeroMemory(Pointer, Size) memset(Pointer, 0, Size)
#define RtlCopyMemory memcpy
#define ExAllocatePoolWithTag(Type, Size, Tag) malloc(Size)
#define ExFreePoolWithTag(Pointer, Tag) free(Pointer)
#define ProbeForWrite(Pointer, Size, Alignment)
#define ObjToGDI(Object, Type) (Object)
#define _SEH2_TRY if (1)
#define _SEH2_EXCEPT(Filter) else
#define _SEH2_GetExceptionCode() STATUS_UNSUCCESSFUL
#define _SEH2_END

typedef uint32_t ULONG, UINT;
typedef int32_t LONG, INT, BOOL, NTSTATUS;
typedef void *HDC, *HFONT;
typedef struct { int Unused; } *FT_Face;
typedef struct { int Unused; } TT_OS2, TT_HoriHeader, TMDIFF, *PTMDIFF;
typedef struct { int Unused; } FT_WinFNT_HeaderRec;
typedef struct { FT_Face Face; } *PSHARED_FACE;
typedef struct { ULONG flType; PSHARED_FACE SharedFace; LONG tmHeight, lfHeight, lfWidth, OriginalWeight; } FONTGDI, *PFONTGDI;
typedef struct { LONG lfHeight, lfWidth, lfWeight; } LOGFONTW;
typedef struct { struct { LOGFONTW elfLogFont; } elfEnumLogfontEx; } ENUMLOGFONT;
typedef struct { PFONTGDI Font; ENUMLOGFONT logfont; } *PTEXTOBJ;
typedef struct { LONG tmHeight, tmOverhang, tmAveCharWidth, tmMaxCharWidth; } TEXTMETRICW;
typedef struct { TEXTMETRICW TextMetric; TMDIFF Diff; } *PTMW_INTERNAL, TMW_INTERNAL;
typedef struct { ULONG otmSize; TEXTMETRICW otmTextMetrics; } OUTLINETEXTMETRICW, *POUTLINETEXTMETRICW;
typedef struct { HFONT hlfntNew; } *PDC_ATTR;
typedef struct { PDC_ATTR pdcattr; } *PDC;
typedef struct { BOOL bScaled; } FONT_DC_SCALE, *PFONT_DC_SCALE;

static BOOL Held;
static LONG OtherHeight;
static PFONTGDI SharedFont;
static unsigned Checks, Failures;

static ULONG IntRequestFontSize(PFONTGDI Font, LONG Width, LONG Height)
{
    ASSERT(Held);
    Font->tmHeight = Font->lfHeight = Height;
    Font->lfWidth = Width;
    return 0;
}

/* Another thread that waits for the lock gets it as soon as it is released, and draws in its own size */
static void OtherThread(void)
{
    Held = TRUE;
    IntRequestFontSize(SharedFont, 0, OtherHeight);
    Held = FALSE;
}

static LONG IntFontScaleValue(PFONT_DC_SCALE Scale, LONG Value, BOOL Horizontal, BOOL ToDevice)
{
    return !Scale->bScaled ? Value : ToDevice ? Value * 2 : Value / 2;
}

static void FT_Set_Transform(FT_Face Face, void *Matrix, void *Delta) { }
static int FT_Get_WinFNT_Header(FT_Face Face, FT_WinFNT_HeaderRec *Header) { return 1; }
static void *FT_Get_Sfnt_Table(FT_Face Face, int Table) { static int Any; return &Any; }
static void IntGetRasterFontScale(FT_WinFNT_HeaderRec *Header, LONG Height, LONG Width, LONG *X, LONG *Y) { *X = *Y = 1; }
static void IntFillTMDiff(PTMDIFF Diff, TEXTMETRICW *Metrics, FT_Face Face, TT_OS2 *Os2) { }
static void EngSetLastError(ULONG Error) { }
static void SetLastNtError(NTSTATUS Status) { }

static void FillTM(TEXTMETRICW *Metrics, PFONTGDI Font, TT_OS2 *Os2, TT_HoriHeader *Hori, FT_WinFNT_HeaderRec *Win, BOOL Size)
{
    ASSERT(Held);
    Metrics->tmHeight = Font->tmHeight;
}

static void IntFontTMToLogical(PFONT_DC_SCALE Scale, TEXTMETRICW *Metrics)
{
    Metrics->tmHeight = IntFontScaleValue(Scale, Metrics->tmHeight, FALSE, FALSE);
}

static void IntFontOTMToLogical(PFONT_DC_SCALE Scale, OUTLINETEXTMETRICW *Metrics)
{
    IntFontTMToLogical(Scale, &Metrics->otmTextMetrics);
}

static UINT IntGetOutlineTextMetrics(PFONTGDI Font, UINT Size, OUTLINETEXTMETRICW *Metrics, BOOL Locked)
{
    ASSERT(Held == Locked);
    if (Metrics)
        Metrics->otmTextMetrics.tmHeight = Font->tmHeight;
    return sizeof(OUTLINETEXTMETRICW);
}

static BOOL TextIntUpdateSize(PTEXTOBJ Text, PFONTGDI Font, BOOL Lock)
{
    if (Lock)
        IntLockFreeType();
    IntRequestFontSize(Font, Text->logfont.elfEnumLogfontEx.elfLogFont.lfWidth, Text->logfont.elfEnumLogfontEx.elfLogFont.lfHeight);
    if (Lock)
        IntUnLockFreeType();
    return TRUE;
}

static BOOL DcScaled;
static PTEXTOBJ Selected;

static PDC DC_LockDc(HDC Dc) { return Dc; }
static void DC_UnlockDc(PDC Dc) { }
static PTEXTOBJ RealizeFontInit(HFONT Font) { return Selected; }
static void TEXTOBJ_UnlockText(PTEXTOBJ Text) { }
static void IntFontInitDcScale(PDC Dc, PFONT_DC_SCALE Scale) { Scale->bScaled = DcScaled; }

#include "text_metrics_lock_freetype.h"
#include "text_metrics_lock_font.h"

static void Check(LONG Height, LONG Expected, const char *What)
{
    Checks++;
    if (Height != Expected)
    {
        Failures++;
        printf("%s, scaled %d: the height is %d instead of %d\n", What, DcScaled, Height, Expected);
    }
}

int main(void)
{
    static const LONG Heights[] = { 12, 16, 41 };
    typeof(*(FT_Face)0) Face = { 0 };
    typeof(*(PSHARED_FACE)0) Shared = { &Face };
    FONTGDI Font = { FO_TYPE_TRUETYPE, &Shared };
    typeof(*(PTEXTOBJ)0) Text = { &Font };
    typeof(*(PDC_ATTR)0) Attributes = { 0 };
    typeof(*(PDC)0) Dc = { &Attributes };

    SharedFont = &Font;
    Selected = &Text;
    for (DcScaled = FALSE; DcScaled <= TRUE; DcScaled++)
    {
        for (int i = 0; i < 3; i++)
        {
            for (int k = 0; k < 3; k++)
            {
                TMW_INTERNAL Metrics;
                OUTLINETEXTMETRICW Outline;
                TMDIFF Diff;

                Text.logfont.elfEnumLogfontEx.elfLogFont.lfHeight = Heights[i];
                OtherHeight = Heights[k];
                Checks++;
                Failures += !ftGdiGetTextMetricsW(&Dc, &Metrics);
                Check(Metrics.TextMetric.tmHeight, Heights[i], "GetTextMetrics");
                Checks++;
                Failures += !NtGdiGetOutlineTextMetricsInternalW(&Dc, sizeof(Outline), &Outline, &Diff);
                Check(Outline.otmTextMetrics.tmHeight, Heights[i], "GetOutlineTextMetrics");
                Checks++;
                Failures += Held != FALSE;
            }
        }
    }
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
