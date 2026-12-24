/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A font that already has the requested size is not sized again, and one that lost it is
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TRUE 1
#define FALSE 0
#define ASSERT(x) do { if (!(x)) { printf("ASSERT %s failed\n", #x); exit(1); } } while (0)
#define ASSERT_FREETYPE_LOCK_HELD()
#define DPRINT(...)
#define DPRINT1(...)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define LF_FACESIZE 32
#define FONTGDI_MAGIC 0x20110311
#define FT_SFNT_OS2 2
#define FT_SFNT_HHEA 3
#define FT_SIZE_REQUEST_TYPE_NOMINAL 0
#define FT_IS_SFNT(Face) TRUE
#define USHORT_MAX 0xFFFF

typedef uint8_t BYTE, *PBYTE;
typedef wchar_t WCHAR;
typedef uint16_t USHORT;
typedef int16_t FT_Short;
typedef uint32_t ULONG, UINT;
typedef int32_t LONG, INT, BOOL, FT_Fixed;
typedef long FT_Long;
typedef int FT_Error;
typedef struct { USHORT Length, MaximumLength; WCHAR *Buffer; } UNICODE_STRING;
typedef struct { USHORT usWinAscent, usWinDescent; FT_Short xAvgCharWidth; } TT_OS2;
typedef struct { FT_Short Ascender, Descender; } TT_HoriHeader;
typedef struct { int pixel_height, ascent, internal_leading; } FT_WinFNT_HeaderRec;
typedef struct { int type; FT_Long width, height; UINT horiResolution, vertResolution; } FT_Size_RequestRec;
typedef struct { const char *family_name; int units_per_EM; BOOL Raster; FT_Long Height, Width; } *FT_Face;
typedef struct { LONG lfHeight, lfWidth; } LOGFONTW;
typedef struct _SHARED_MEM *PSHARED_MEM;
#include "font_family_lookup_types.h"
typedef struct
{
    ULONG iUnique, Magic;
    PSHARED_FACE SharedFace;
    LONG tmHeight, tmAscent, tmDescent, tmInternalLeading, lfHeight, lfWidth;
} FONTGDI, *PFONTGDI;

static TT_OS2 Os2 = { 1900, 500, 1000 };
static TT_HoriHeader Hhea = { 1900, -500 };
static unsigned Requests, Failures;
static BOOL Refuse;

static long FT_MulDiv(long a, long b, long c) { return (a * b + c / 2) / c; }
static long FT_MulFix(long a, long b) { return (a * b + 0x8000) >> 16; }
static long FT_DivFix(long a, long b) { return ((a << 16) + b / 2) / b; }
static LONG IntGdiLoadVDMX(FT_Face Face, LONG Height, LONG *Max, LONG *Min) { return 0; }

static void *FT_Get_Sfnt_Table(FT_Face Face, int Table)
{
    return Face->Raster ? NULL : Table == FT_SFNT_OS2 ? (void *)&Os2 : (void *)&Hhea;
}

static int FT_Get_WinFNT_Header(FT_Face Face, FT_WinFNT_HeaderRec *Header)
{
    Header->pixel_height = 13;
    Header->ascent = 11;
    Header->internal_leading = 2;
    return 0;
}

static void IntGetRasterFontScale(FT_WinFNT_HeaderRec *Header, LONG Height, LONG Width, LONG *X, LONG *Y)
{
    *X = *Y = max(abs(Height) / 13, 1);
}

static int FT_Request_Size(FT_Face Face, FT_Size_RequestRec *Request)
{
    Requests++;
    if (Refuse)
        return 1;
    Face->Height = Request->height;
    Face->Width = Request->width;
    return 0;
}

#include "font_size_request_code.h"

/* The face must end up as if it had been sized just now, after so many real requests */
static void Size(PFONTGDI Font, LONG Width, LONG Height, unsigned Want, const char *What)
{
    __typeof__(*(FT_Face)0) FreshFace = *Font->SharedFace->Face;
    SHARED_FACE FreshShared = { &FreshFace };
    FONTGDI Fresh = { 1000, 0, &FreshShared };

    Requests = 0;
    if (IntRequestFontSize(Font, Width, Height) || Requests != Want)
    {
        printf("FAILED: %s: %u requests, not %u\n", What, Requests, Want);
        Failures++;
    }
    IntRequestFontSize(&Fresh, Width, Height);
    if (FreshFace.Height != Font->SharedFace->Face->Height || FreshFace.Width != Font->SharedFace->Face->Width ||
        memcmp(&Fresh.tmHeight, &Font->tmHeight, sizeof(FONTGDI) - offsetof(FONTGDI, tmHeight)) || Fresh.Magic != Font->Magic)
    {
        printf("FAILED: %s: the font has another size\n", What);
        Failures++;
    }
}

int main(void)
{
    __typeof__(*(FT_Face)0) Face = { "Outline", 2048 }, RasterFace = { "Raster", 0, TRUE };
    SHARED_FACE Shared = { &Face }, RasterShared = { &RasterFace };
    FONTGDI Font = { 1, 0, &Shared }, Variant = { 2, 0, &Shared }, Raster = { 3, 0, &RasterShared }, Clone;
    LOGFONTW Link = { -40, 0 };

    Size(&Font, 0, -12, 1, "the first request");
    Size(&Font, 0, -12, 0, "the same request");
    Size(&Font, 0, -16, 1, "another height");
    Size(&Font, 20, -16, 1, "another width");
    Size(&Font, 20, 16, 1, "a cell height");
    Size(&Font, 20, 16, 0, "the same cell height");
    Size(&Font, 0, 0, 1, "the default size");
    Size(&Font, 0, 0, 0, "the default size again");
    Size(&Variant, 0, 0, 0, "another font of the same face");
    Size(&Font, 0, 0, 0, "the first font of the face again");

    IntRequestFontSizeEx(&Shared, &Link);
    Size(&Font, 0, 0, 1, "after the face was sized as a linked font");

    Refuse = TRUE;
    Requests = 0;
    if (!IntRequestFontSize(&Font, 0, -30))
        Failures++, printf("FAILED: a refused size is reported\n");
    Refuse = FALSE;
    Size(&Font, 0, -30, 1, "after a refused request");
    Refuse = TRUE;
    IntRequestFontSize(&Font, 0, -31);
    Refuse = FALSE;
    Size(&Font, 0, -30, 1, "the previous size after a refused one");

    Size(&Raster, 0, -13, 0, "a raster font");
    Size(&Raster, 0, -26, 0, "a raster font in another size");

    /* A font is cloned with its ID and with the size that it has at that moment */
    Size(&Font, 0, -32, 1, "the size that is cloned");
    Clone = Font;
    Size(&Font, 0, -12, 1, "the font after it was cloned");
    Size(&Clone, 0, -12, 0, "the clone in the size of the font");
    Size(&Clone, 0, -32, 1, "the clone in its first size");
    Size(&Font, 0, -32, 0, "the font in the size of the clone");
    Size(&Font, 0, -12, 1, "the font in its own size");

    printf("%u failures\n", Failures);
    return Failures != 0;
}
