/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Text looks each character of a font up once and forgets the characters of a released font
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IN
#define _In_
#define _Inout_
#define _Out_
#define _ANONYMOUS_UNION
#define DUMMYUNIONNAME
#define FASTCALL
#define TRUE 1
#define FALSE 0
#define ASSERT(x) do { if (!(x)) { printf("ASSERT %s failed\n", #x); exit(1); } } while (0)
#define ASSERT_FREETYPE_LOCK_HELD() ASSERT(Locked)
#define DPRINT(...)
#define DPRINT1(...)
#define RtlEqualMemory(a, b, n) (!memcmp(a, b, n))
#define ExFreePoolWithTag(p, tag) ((void)(p))
#define TT_PLATFORM_MICROSOFT 3
#define FT_ENCODING_MS_SYMBOL 1
#define FT_ENCODING_UNICODE 2
#define FT_RENDER_MODE_LCD 3
#define FT_LOAD_NO_BITMAP 8
#define FT_LOAD_NO_HINTING 2
#define FT_IS_SCALABLE(Face) TRUE

typedef uint8_t BYTE;
typedef uint16_t WORD;
typedef uint32_t DWORD, ULONG, UINT, FT_UInt;
typedef uintptr_t ULONG_PTR;
typedef int32_t LONG, INT, BOOL, FT_Int32, FT_Error;
typedef const void *LPCVOID;
typedef long FT_Pos;
typedef struct { int platform_id, encoding; } *FT_CharMap;
typedef struct { struct { FT_Pos x; } advance; } *FT_GlyphSlot;
typedef struct
{
    FT_CharMap *charmaps;
    int num_charmaps;
    FT_CharMap charmap;
    const char *family_name;
    FT_GlyphSlot glyph;
    UINT Base;
} *FT_Face;
typedef struct { int32_t xx, xy, yx, yy; } FT_Matrix;
typedef struct { struct { struct { long x; } advance; } root; } *FT_BitmapGlyph;
typedef struct { int Unused; } FT_WinFNT_HeaderRec;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { FT_Face Face; LONG RefCount; void *Memory, *Gsub; int EnglishUS, UserLanguage; } *PSHARED_FACE;

#pragma pack(push, 1)
#include "glyph_index_types.h"

static const FT_Matrix identityMat = { 0x10000, 0, 0, 0x10000 };
static int Locked;
static unsigned Lookups, Searches, Failures;
static __typeof__(*(FT_BitmapGlyph)0) Rendered;

static void IntLockFreeType(void) { ASSERT(!Locked); Locked = 1; }
static void IntUnLockFreeType(void) { ASSERT(Locked); Locked = 0; }
static void RemoveCacheEntries(FT_Face Face) { }
static void FT_Done_Face(FT_Face Face) { }
static void SharedMem_Release(void *Memory) { }
static void SharedFaceCache_Release(int *Cache) { }
static FT_Int32 IntGetGlyphLoadFlags(FT_Face Face) { return 0; }
static BOOL IntGetDeviceAdvance64(FT_Face Face, UINT Index, FT_Pos *Advance) { return FALSE; }
static FT_Pos IntGetScaledAdvance64(FT_Face Face, FT_GlyphSlot Slot) { return Slot->advance.x; }
static int FT_Load_Glyph(FT_Face Face, int Index, FT_Int32 Flags) { return 1; }
static int FT_Get_WinFNT_Header(FT_Face Face, FT_WinFNT_HeaderRec *Header) { return 1; }
static void IntGetRasterFontScale(FT_WinFNT_HeaderRec *Header, LONG Height, LONG Width, LONG *X, LONG *Y) { }

static FT_BitmapGlyph IntFindGlyphCache(const FONT_CACHE_ENTRY *Cache)
{
    Searches++;
    return &Rendered;
}

/* A symbol charmap has only its private characters, a Unicode one all below 0x3000 */
static FT_UInt FT_Get_Char_Index(FT_Face Face, ULONG Char)
{
    ASSERT(Locked);
    Lookups++;
    if (Face->charmap->encoding == FT_ENCODING_MS_SYMBOL)
        return Char >= 0xf000 && Char < 0xf100 ? Face->Base + Char - 0xf000 + 1 : 0;
    return Char < 0x3000 ? Face->Base + Char + 7 : 0;
}

#include "glyph_index_code.h"

static void Check(int Condition, const char *What)
{
    if (!Condition)
    {
        printf("FAILED: %s (%u lookups)\n", What, Lookups);
        Failures++;
    }
}

int main(void)
{
    __typeof__(*(FT_CharMap)0) Unicode = { TT_PLATFORM_MICROSOFT, FT_ENCODING_UNICODE };
    __typeof__(*(FT_CharMap)0) Symbol = { TT_PLATFORM_MICROSOFT, FT_ENCODING_MS_SYMBOL };
    FT_CharMap Plain[] = { &Unicode }, Both[] = { &Unicode, &Symbol };
    __typeof__(*(FT_Face)0) First = { Plain, 1, &Unicode, "First", NULL, 0 };
    __typeof__(*(FT_Face)0) Second = { Plain, 1, &Unicode, "Second", NULL, 0x10000 };
    __typeof__(*(FT_Face)0) Symbols = { Both, 2, &Unicode, "Symbols", NULL, 0x20000 };
    __typeof__(*(PSHARED_FACE)0) Shared = { &First, 2 };
    FONT_CACHE_ENTRY Cache;
    FT_Pos Advance = 0;
    UINT Char, Pass, Wrong = 0;

    IntLockFreeType();
    Check(get_glyph_index(&First, 'a') == 'a' + 7 && Lookups == 1, "the first lookup asks the font");
    Check(get_glyph_index(&First, 'a') == 'a' + 7 && Lookups == 1, "the second lookup asks nothing");
    Check(get_glyph_index(&Second, 'a') == 0x10000 + 'a' + 7, "another font has its own glyphs");
    Check(get_glyph_index(&First, 'b') == 'b' + 7, "another character");

    Lookups = 0;
    Check(get_glyph_index(&First, 0x4e00) == 0 && Lookups == 1, "a character the font lacks");
    Check(get_glyph_index(&First, 0x4e00) == 0 && Lookups == 1, "a missing character is remembered as missing");

    for (Pass = 0; Pass < 2; Pass++)
    {
        for (Char = 0; Char < 0x3000; Char++)
        {
            Wrong += get_glyph_index(&First, Char) != Char + 7;
            Wrong += get_glyph_index(&Second, Char) != 0x10000 + Char + 7;
        }
    }
    Check(Wrong == 0, "characters that share a slot keep their own glyph");

    Check(get_glyph_index(&Symbols, 'a') == 0x20000 + 'a' + 7, "a symbol font through its Unicode charmap");
    Symbols.charmap = &Symbol;
    Check(get_glyph_index(&Symbols, 'a') == 0x20000 + 'a' + 1, "another selected charmap has other glyphs");
    Lookups = 0;
    Check(get_glyph_index(&Symbols, 'a') == 0x20000 + 'a' + 1 && Lookups == 0, "a symbol is looked up once");

    Check(get_glyph_index(&First, 'a') == 'a' + 7 && get_glyph_index(&Second, 'z') == 0x10000 + 'z' + 7,
          "before the release");
    SharedFace_Release(&Shared, FALSE);
    Lookups = 0;
    Check(get_glyph_index(&First, 'a') == 'a' + 7 && Lookups == 0, "a font still in use stays known");
    SharedFace_Release(&Shared, FALSE);
    First.Base = 0x30000;
    Check(get_glyph_index(&First, 'a') == 0x30000 + 'a' + 7, "a new font at the address of a released one");
    Lookups = 0;
    Check(get_glyph_index(&Second, 'z') == 0x10000 + 'z' + 7 && Lookups == 0, "the other font stays known");

    memset(&Cache, 0, sizeof(Cache));
    Cache.Hashed.Face = &Second;
    Cache.Hashed.GlyphIndex = 5;
    Cache.Hashed.matTransform = identityMat;
    Rendered.root.advance.x = 6 << 16;
    Check(IntGetRealGlyphAdvance(&Cache, &Advance) && Advance == 6 * 64 && Searches == 1, "a rendered glyph's width");
    Advance = 0;
    Check(IntGetRealGlyphAdvance(&Cache, &Advance) && Advance == 6 * 64, "a rendered glyph's width again");
    Check(Searches == 1, "the width of a rendered glyph is searched once");
    IntUnLockFreeType();

    printf("%u failures\n", Failures);
    return Failures != 0;
}
