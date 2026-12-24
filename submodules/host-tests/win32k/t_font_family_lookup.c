/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Enumerating one font family measures the fonts of that family only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FASTCALL
#define TRUE 1
#define FALSE 0
#define ASSERT(x) do { if (!(x)) { printf("ASSERT %s failed\n", #x); exit(1); } } while (0)
#define ASSERT_FREETYPE_LOCK_HELD()
#define CONTAINING_RECORD(p, type, field) ((type *)((char *)(p) - offsetof(type, field)))
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof(*(a)))
#define RtlCopyMemory memcpy
#define UNICODE_NULL 0
#define min(a, b) ((a) < (b) ? (a) : (b))
#define LF_FACESIZE 32
#define DEFAULT_CHARSET 1
#define SHIFTJIS_CHARSET 128
#define MAC_CHARSET 77
#define OEM_CHARSET 255
#define TRUETYPE_FONTTYPE 4
#define TT_NAME_ID_FONT_FAMILY 1
#define TT_NAME_ID_FULL_NAME 4
#define TT_PLATFORM_MICROSOFT 3
#define TT_MS_ID_SYMBOL_CS 0
#define TT_MS_ID_UNICODE_CS 1
#define LANG_ENGLISH 9
#define SUBLANG_DEFAULT 1
#define MAKELANGID(p, s) (((s) << 10) | (p))
#define PRIMARYLANGID(l) ((l) & 0x3ff)

typedef uint8_t BYTE, BOOLEAN, *PBYTE;
typedef wchar_t WCHAR;
typedef const WCHAR *PCWSTR, *LPCWSTR;
typedef uint16_t USHORT, FT_UShort;
typedef uint32_t ULONG, UINT;
typedef int32_t LONG, INT, BOOL;
typedef struct { USHORT Length, MaximumLength; WCHAR *Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { USHORT platform_id, encoding_id, language_id, name_id; BYTE *string; UINT string_len; } FT_SfntName;
typedef struct { int Count; FT_SfntName Names[4]; } *FT_Face;
typedef struct { BYTE lfCharSet; WCHAR lfFaceName[LF_FACESIZE]; } LOGFONTW;
typedef struct { struct { LOGFONTW elfLogFont; WCHAR elfFullName[64]; } EnumLogFontEx; ULONG FontType; } FONTFAMILYINFO, *PFONTFAMILYINFO;
typedef struct _SHARED_MEM *PSHARED_MEM;
#define VOID void
#include "font_family_lookup_types.h"
typedef struct { PSHARED_FACE SharedFace; BYTE CharSet; BOOLEAN IsVertical; } FONTGDI, *PFONTGDI;
typedef struct { LIST_ENTRY ListEntry; FONTGDI *Font; BYTE NotEnum; } FONT_ENTRY, *PFONT_ENTRY;

static USHORT gusLanguageID;
static unsigned Fills, NameReads, Failures;
static BOOL NoMemory;

static int _wcsnicmp(const WCHAR *a, const WCHAR *b, size_t n)
{
    for (; n && *a && tolower(*a) == tolower(*b); a++, b++)
        n--;
    return n ? tolower(*a) - tolower(*b) : 0;
}

static size_t Length(const WCHAR *s)
{
    size_t n = 0;

    while (s[n])
        n++;
    return n;
}

static void RtlInitUnicodeString(PUNICODE_STRING String, const WCHAR *Source)
{
    String->Buffer = (WCHAR *)Source;
    String->Length = String->MaximumLength = Source ? Length(Source) * sizeof(WCHAR) : 0;
}

static BOOLEAN RtlEqualUnicodeString(const UNICODE_STRING *a, const UNICODE_STRING *b, BOOLEAN IgnoreCase)
{
    return a->Length == b->Length && _wcsnicmp(a->Buffer, b->Buffer, a->Length / sizeof(WCHAR)) == 0;
}

static void RtlFreeUnicodeString(PUNICODE_STRING String) { }

static void RtlStringCbCopyW(WCHAR *Dest, size_t Size, const WCHAR *Source)
{
    size_t n = min(Length(Source), Size / sizeof(WCHAR) - 1);

    memcpy(Dest, Source, n * sizeof(WCHAR));
    Dest[n] = 0;
}

static void IntSwapEndian(void *Buffer, ULONG Bytes)
{
    BYTE *p = Buffer, t;

    for (; Bytes >= 2; Bytes -= 2, p += 2)
        t = p[0], p[0] = p[1], p[1] = t;
}

static int FT_Get_Sfnt_Name_Count(FT_Face Face) { return Face->Count; }

static int FT_Get_Sfnt_Name(FT_Face Face, int i, FT_SfntName *Name)
{
    NameReads++;
    *Name = Face->Names[i];
    return 0;
}

static int IntGetFontLocalizedName(PUNICODE_STRING Name, PSHARED_FACE SharedFace, FT_UShort NameID, FT_UShort LangID)
{
    PSHARED_FACE_CACHE Cache = PRIMARYLANGID(LangID) == LANG_ENGLISH ? &SharedFace->EnglishUS : &SharedFace->UserLanguage;
    PUNICODE_STRING Cached = NameID == TT_NAME_ID_FONT_FAMILY ? &Cache->FontFamily : &Cache->FullName;
    int i, Best = -1;

    if (NoMemory)
        return -1;
    if (!Cached->Buffer)
    {
        for (i = 0; i < SharedFace->Face->Count; i++)
        {
            if (SharedFace->Face->Names[i].name_id == NameID &&
                (Best < 0 || SharedFace->Face->Names[i].language_id == LangID))
                Best = i;
        }
        ASSERT(Best >= 0);
        Cached->Length = SharedFace->Face->Names[Best].string_len;
        Cached->Buffer = malloc(Cached->Length);
        memcpy(Cached->Buffer, SharedFace->Face->Names[Best].string, Cached->Length);
        IntSwapEndian(Cached->Buffer, Cached->Length);
    }
    *Name = *Cached;
    return 0;
}

/* The names that the metrics of the font report, which start with @ for the vertical variant */
static void ReportName(PFONTGDI FontGDI, FT_UShort NameID, WCHAR *Dest, size_t Count)
{
    UNICODE_STRING Name = { 0 };
    WCHAR Whole[80];
    size_t n;

    if (IntGetFontLocalizedName(&Name, FontGDI->SharedFace, NameID, gusLanguageID))
        return;
    n = Name.Length / sizeof(WCHAR);
    Whole[0] = L'@';
    memcpy(Whole + FontGDI->IsVertical, Name.Buffer, Name.Length);
    Whole[n + FontGDI->IsVertical] = 0;
    RtlStringCbCopyW(Dest, Count * sizeof(WCHAR), Whole);
}

static void FontFamilyFillInfo(PFONTFAMILYINFO Info, LPCWSTR FaceName, LPCWSTR FullName, PFONTGDI FontGDI)
{
    Fills++;
    memset(Info, 0, sizeof(*Info));
    Info->FontType = TRUETYPE_FONTTYPE;
    Info->EnumLogFontEx.elfLogFont.lfCharSet = FontGDI->CharSet;
    ReportName(FontGDI, TT_NAME_ID_FONT_FAMILY, Info->EnumLogFontEx.elfLogFont.lfFaceName, LF_FACESIZE);
    ReportName(FontGDI, TT_NAME_ID_FULL_NAME, Info->EnumLogFontEx.elfFullName, 64);
}

#include "font_family_lookup_code.h"

#define FONTS 60
static __typeof__(*(FT_Face)0) Faces[FONTS];
static SHARED_FACE Shared[FONTS];
static FONTGDI Fonts[FONTS];
static FONT_ENTRY Entries[FONTS];
static LIST_ENTRY Head = { &Head, &Head };
static int FontCount;

static void AddName(FT_Face Face, USHORT NameID, USHORT Language, const WCHAR *Text)
{
    FT_SfntName *Name = &Face->Names[Face->Count++];

    Name->platform_id = TT_PLATFORM_MICROSOFT;
    Name->encoding_id = TT_MS_ID_UNICODE_CS;
    Name->language_id = Language;
    Name->name_id = NameID;
    Name->string_len = Length(Text) * sizeof(WCHAR);
    Name->string = malloc(Name->string_len);
    memcpy(Name->string, Text, Name->string_len);
    IntSwapEndian(Name->string, Name->string_len);
}

static FONTGDI *Add(PSHARED_FACE Face, BYTE CharSet, BOOLEAN Vertical)
{
    FONTGDI *Font = &Fonts[FontCount];
    LIST_ENTRY *Entry = &Entries[FontCount].ListEntry;

    ASSERT(FontCount < FONTS);
    Font->SharedFace = Face;
    Font->CharSet = CharSet;
    Font->IsVertical = Vertical;
    Entries[FontCount++].Font = Font;
    Entry->Blink = Head.Blink;
    Entry->Flink = &Head;
    Head.Blink->Flink = Entry;
    Head.Blink = Entry;
    return Font;
}

static PSHARED_FACE Font(const WCHAR *Family, const WCHAR *Full, const WCHAR *Local, BYTE CharSet)
{
    PSHARED_FACE Face = &Shared[FontCount];

    Face->Face = &Faces[FontCount];
    AddName(Face->Face, TT_NAME_ID_FONT_FAMILY, 0x409, Family);
    if (Local)
        AddName(Face->Face, TT_NAME_ID_FONT_FAMILY, 0x411, Local);
    AddName(Face->Face, TT_NAME_ID_FULL_NAME, 0x409, Full);
    Add(Face, CharSet, FALSE);
    return Face;
}

/* Name is what is asked for, Count and Measured what must come back and at how many measured fonts */
static void Ask(const WCHAR *Name, BYTE CharSet, LONG Count, unsigned Measured, const char *What)
{
    static FONTFAMILYINFO Info[FONTS];
    LOGFONTW LogFont = { CharSet };
    LONG Found = 0;

    RtlStringCbCopyW(LogFont.lfFaceName, sizeof(LogFont.lfFaceName), Name);
    Fills = 0;
    GetFontFamilyInfoForList(&LogFont, Info, NULL, &Found, FONTS, &Head);
    if (Found != Count || Fills != Measured)
    {
        printf("FAILED: %s: %d fonts of %d, %u measured of %u\n", What, Found, Count, Fills, Measured);
        Failures++;
    }
}

int main(void)
{
    PSHARED_FACE Gothic;
    WCHAR Other[] = L"Filler 00";
    int i;

    gusLanguageID = 0x409;
    Font(L"Segoe UI", L"Segoe UI", NULL, 0);
    Font(L"Segoe UI", L"Segoe UI Bold", NULL, 0);
    Font(L"Segoe UI Symbol", L"Segoe UI Symbol", NULL, 0);
    Font(L"A family with a name of more than thirty-one characters", L"Long", NULL, 0);
    Gothic = Font(L"MS Gothic", L"MS Gothic", L"\uff2d\uff33 Gothic", SHIFTJIS_CHARSET);
    Add(Gothic, SHIFTJIS_CHARSET, TRUE);
    Font(L"Mac only", L"Mac only", NULL, MAC_CHARSET);
    while (FontCount < FONTS)
    {
        Other[7] = L'0' + FontCount / 10;
        Other[8] = L'0' + FontCount % 10;
        Font(Other, Other, NULL, 0);
    }

    Ask(L"Segoe UI", DEFAULT_CHARSET, 2, 2, "a family");
    Ask(L"SEGOE ui", DEFAULT_CHARSET, 2, 2, "a family in another case");
    Ask(L"Segoe UI Bold", DEFAULT_CHARSET, 1, 1, "a full name");
    Ask(L"Segoe", DEFAULT_CHARSET, 0, 0, "the start of a name");
    Ask(L"No such font", DEFAULT_CHARSET, 0, 0, "an unknown name");
    Ask(L"A family with a name of more than thirty-one characters", DEFAULT_CHARSET, 1, 1, "a long name");
    Ask(L"Segoe UI", SHIFTJIS_CHARSET, 0, 0, "a family in a character set it lacks");
    Ask(L"MS Gothic", DEFAULT_CHARSET, 1, 1, "a family with a vertical variant");
    Ask(L"@MS Gothic", DEFAULT_CHARSET, 1, 1, "the vertical variant");
    Ask(L"\uff2d\uff33 Gothic", DEFAULT_CHARSET, 1, 1, "the name in the other language");
    Ask(L"@\uff2d\uff33 Gothic", SHIFTJIS_CHARSET, 1, 1, "the vertical variant in the other language");
    Ask(L"Mac only", DEFAULT_CHARSET, 0, 1, "a TrueType font in the Mac character set");
    Ask(L"", DEFAULT_CHARSET, FONTS - 1, FONTS, "all fonts");

    NameReads = 0;
    Ask(L"No such font", DEFAULT_CHARSET, 0, 0, "an unknown name again");
    if (NameReads != 0)
    {
        printf("FAILED: %u names read from the font files again\n", NameReads);
        Failures++;
    }

    gusLanguageID = 0x411;
    Ask(L"\uff2d\uff33 Gothic", DEFAULT_CHARSET, 1, 1, "the name in the user's language");
    Ask(L"MS Gothic", DEFAULT_CHARSET, 1, 1, "the English name for a Japanese user");
    Ask(L"@MS Gothic", DEFAULT_CHARSET, 1, 1, "the English name of the vertical variant for a Japanese user");

    for (i = 0; i < FONTS; i++)
        memset(&Shared[i].EnglishUS, 0, sizeof(Shared[i].EnglishUS));
    gusLanguageID = 0x409;
    NoMemory = TRUE;
    Ask(L"Segoe UI", DEFAULT_CHARSET, 0, 0, "fonts whose names cannot be read");

    printf("%u failures\n", Failures);
    return Failures != 0;
}
