/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Measuring text loads each glyph of a font once and forgets the glyphs of a released font
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IN
#define OUT
#define _In_
#define _Inout_
#define _Out_
#define _ANONYMOUS_UNION
#define DUMMYUNIONNAME
#define TRUE 1
#define FALSE 0
#define ASSERT(x) do { if (!(x)) { printf("ASSERT %s failed\n", #x); exit(1); } } while (0)
#define ASSERT_FREETYPE_LOCK_HELD()
#define DPRINT1(...)
#define RtlEqualMemory(a, b, n) (!memcmp(a, b, n))
#define CONTAINING_RECORD(p, type, field) (Records++, (type *)((char *)(p) - offsetof(type, field)))
#define ExFreePoolWithTag(p, tag) free(p)
#define MAX_FONT_CACHE 1024
#define FT_RENDER_MODE_LCD 3
#define FT_LOAD_NO_BITMAP 8
#define FT_LOAD_NO_HINTING 2
#define FT_IS_SCALABLE(Face) TRUE

typedef uint8_t BYTE;
typedef uint16_t WORD;
typedef uint32_t DWORD, ULONG, UINT;
typedef int32_t LONG, INT, BOOL, FT_Int32, FT_Error;
typedef const void *LPCVOID;
typedef long FT_Pos;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { int32_t xx, xy, yx, yy; } FT_Matrix;
typedef struct { struct { struct { long x; } advance; } root; } *FT_BitmapGlyph;
typedef void *FT_Glyph;
typedef struct { struct { FT_Pos x; } advance; } *FT_GlyphSlot;
typedef struct { FT_GlyphSlot glyph; int Unit; } *FT_Face;
typedef struct { int Unused; } FT_WinFNT_HeaderRec;

#pragma pack(push, 1)
#include "glyph_advance_types.h"

static LIST_ENTRY g_FontCacheListHead = { &g_FontCacheListHead, &g_FontCacheListHead };
static UINT g_FontCacheNumEntries;
static const FT_Matrix identityMat = { 0x10000, 0, 0, 0x10000 };
static unsigned Loads, Records, Failures;
static int LoadFails;

static void RemoveEntryList(PLIST_ENTRY Entry)
{
    Entry->Blink->Flink = Entry->Flink;
    Entry->Flink->Blink = Entry->Blink;
}

static void InsertHeadList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    Entry->Flink = Head->Flink;
    Entry->Blink = Head;
    Head->Flink->Blink = Entry;
    Head->Flink = Entry;
}

static void FT_Done_Glyph(FT_Glyph Glyph) { free(Glyph); }
static FT_Int32 IntGetGlyphLoadFlags(FT_Face Face) { return 0; }
static BOOL IntGetDeviceAdvance64(FT_Face Face, UINT Index, FT_Pos *Advance) { return FALSE; }
static FT_Pos IntGetScaledAdvance64(FT_Face Face, FT_GlyphSlot Slot) { return Slot->advance.x; }
static int FT_Get_WinFNT_Header(FT_Face Face, FT_WinFNT_HeaderRec *Header) { return 1; }
static void IntGetRasterFontScale(FT_WinFNT_HeaderRec *Header, LONG Height, LONG Width, LONG *X, LONG *Y) { }

static int FT_Load_Glyph(FT_Face Face, int Index, FT_Int32 Flags)
{
    if (LoadFails)
        return 1;
    Loads++;
    Face->glyph->advance.x = (Index + 1) * Face->Unit;
    return 0;
}

#include "glyph_advance_code.h"

static void Check(int Condition, const char *What)
{
    if (!Condition)
    {
        printf("FAILED: %s (%u loads)\n", What, Loads);
        Failures++;
    }
}

static BOOL Measure(FT_Face Face, INT Index, LONG Height, BYTE Bold, FT_Pos *Advance)
{
    FONT_CACHE_ENTRY Cache;

    memset(&Cache, 0, sizeof(Cache));
    Cache.Hashed.Face = Face;
    Cache.Hashed.GlyphIndex = Index;
    Cache.Hashed.lfHeight = Height;
    Cache.Hashed.Aspect.Emu.Bold = Bold;
    Cache.Hashed.matTransform = identityMat;
    return IntGetRealGlyphAdvance(&Cache, Advance);
}

static void MakeGlyph(FONT_CACHE_ENTRY *Cache, FT_Face Face, INT Index)
{
    memset(Cache, 0, sizeof(*Cache));
    Cache->Hashed.Face = Face;
    Cache->Hashed.GlyphIndex = Index;
    Cache->Hashed.lfHeight = -12;
    Cache->Hashed.matTransform = identityMat;
    Cache->dwHash = IntGetHash(&Cache->Hashed, sizeof(Cache->Hashed) / sizeof(DWORD));
}

static void CacheGlyph(FT_Face Face, INT Index)
{
    PFONT_CACHE_ENTRY Entry = malloc(sizeof(*Entry));

    MakeGlyph(Entry, Face, Index);
    Entry->BitmapGlyph = malloc(sizeof(*Entry->BitmapGlyph));
    Entry->BitmapGlyph->root.advance.x = Index + 1;
    Entry->HashNext = g_FontCacheBuckets[Entry->dwHash % FONT_CACHE_BUCKETS];
    g_FontCacheBuckets[Entry->dwHash % FONT_CACHE_BUCKETS] = Entry;
    InsertHeadList(&g_FontCacheListHead, &Entry->ListEntry);
    g_FontCacheNumEntries++;
}

static INT FindGlyph(FT_Face Face, INT Index)
{
    FONT_CACHE_ENTRY Cache;
    FT_BitmapGlyph Glyph;

    MakeGlyph(&Cache, Face, Index);
    Glyph = IntFindGlyphCache(&Cache);
    return Glyph ? Glyph->root.advance.x : 0;
}

int main(void)
{
    __typeof__(*(FT_GlyphSlot)0) Slot = { { 0 } };
    __typeof__(*(FT_Face)0) First = { &Slot, 64 }, Second = { &Slot, 32 };
    FT_Pos Advance = 0;
    INT i, Pass, Wrong = 0;

    Check(Measure(&First, 5, -12, 0, &Advance) && Advance == 6 * 64, "first measurement");
    Check(Loads == 1, "the first measurement loads the glyph");
    Advance = 0;
    Check(Measure(&First, 5, -12, 0, &Advance) && Advance == 6 * 64, "second measurement");
    Check(Loads == 1, "the second measurement loads nothing");

    Check(Measure(&First, 5, -12, 1, &Advance) && Advance == 7 * 64 && Loads == 2, "emulated bold is another glyph");
    First.Unit = 128;
    Check(Measure(&First, 5, -24, 0, &Advance) && Advance == 6 * 128 && Loads == 3, "another height is another glyph");
    First.Unit = 64;
    Check(Measure(&Second, 5, -12, 0, &Advance) && Advance == 6 * 32 && Loads == 4, "another font is another glyph");

    for (Pass = 0; Pass < 2; Pass++)
    {
        for (i = 0; i < 5000; i++)
            Wrong += !Measure(&First, i, -12, 0, &Advance) || Advance != (i + 1) * 64;
    }
    Check(Wrong == 0, "glyphs that share a slot keep their own advance");

    Check(Measure(&First, 5, -12, 0, &Advance) && Measure(&Second, 7, -12, 0, &Advance), "before the release");
    RemoveCacheEntries(&First);
    First.Unit = 100;
    Check(Measure(&First, 5, -12, 0, &Advance) && Advance == 6 * 100, "a new font at the address of a released one");
    Loads = 0;
    Check(Measure(&Second, 7, -12, 0, &Advance) && Advance == 8 * 32 && Loads == 0, "the other font stays cached");

    RemoveCacheEntries(&First);
    LoadFails = 1;
    Check(!Measure(&First, 9, -12, 0, &Advance), "a glyph that does not load has no advance");
    LoadFails = 0;
    Check(Measure(&First, 9, -12, 0, &Advance) && Advance == 10 * 100, "a failed load is not kept");

    for (i = 0; i < 1000; i++)
        CacheGlyph(&Second, i);
    Records = 0;
    for (i = 0; i < 1000; i++)
        Wrong += FindGlyph(&Second, i) != i + 1;
    Check(Wrong == 0, "every cached glyph is found");
    Check(FindGlyph(&Second, 1000) == 0 && FindGlyph(&First, 5) == 0, "a glyph that is not cached");
    Check(Records < 2000, "finding a glyph does not walk through all of the others");
    Check(CONTAINING_RECORD(g_FontCacheListHead.Flink, FONT_CACHE_ENTRY, ListEntry)->Hashed.GlyphIndex == 999 &&
          CONTAINING_RECORD(g_FontCacheListHead.Blink, FONT_CACHE_ENTRY, ListEntry)->Hashed.GlyphIndex == 0,
          "the glyph used last is the last to go");
    CacheGlyph(&First, 5);
    RemoveCacheEntries(&Second);
    Check(g_FontCacheNumEntries == 1 && FindGlyph(&Second, 7) == 0 && FindGlyph(&First, 5) == 6,
          "a released font takes its glyphs along and no others");

    printf("%u failures\n", Failures);
    return Failures != 0;
}
