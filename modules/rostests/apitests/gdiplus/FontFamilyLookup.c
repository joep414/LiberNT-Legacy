/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that finding an installed font family by its name does not enumerate the fonts again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <objbase.h>
#include <gdiplus.h>

typedef INT (WINAPI *ENUM_FAMILIES)(HDC, LPCWSTR, FONTENUMPROCW, LPARAM);

static ENUM_FAMILIES g_EnumFamilies;
static LONG g_Enumerations;

static INT WINAPI
HookEnumFamilies(HDC hdc, LPCWSTR Family, FONTENUMPROCW Proc, LPARAM Context)
{
    InterlockedIncrement(&g_Enumerations);
    return g_EnumFamilies(hdc, Family, Proc, Context);
}

static UINT
PatchImport(HMODULE Module, PVOID Old, PVOID New)
{
    PBYTE Base = (PBYTE)Module;
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    PIMAGE_DATA_DIRECTORY Directory = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    PIMAGE_IMPORT_DESCRIPTOR Import = (PIMAGE_IMPORT_DESCRIPTOR)(Base + Directory->VirtualAddress);
    UINT Count = 0;

    if (!Directory->VirtualAddress)
        return 0;
    for (; Import->Name; Import++)
    {
        PVOID *Thunk;

        for (Thunk = (PVOID *)(Base + Import->FirstThunk); *Thunk; Thunk++)
        {
            DWORD Protection;

            if (*Thunk != Old || !VirtualProtect(Thunk, sizeof(*Thunk), PAGE_READWRITE, &Protection))
                continue;
            *Thunk = New;
            VirtualProtect(Thunk, sizeof(*Thunk), Protection, &Protection);
            Count++;
        }
    }
    return Count;
}

static VOID
CheckFamily(PCWSTR Name, PCWSTR Expected)
{
    WCHAR Found[LF_FACESIZE] = L"";
    GpFontFamily *Family = NULL;
    GpStatus Status;

    g_Enumerations = 0;
    Status = GdipCreateFontFamilyFromName(Name, NULL, &Family);
    ok(Status == Ok, "%s: status %d\n", wine_dbgstr_w(Name), Status);
    ok(g_Enumerations == 0, "%s: the fonts were enumerated %ld times\n", wine_dbgstr_w(Name), g_Enumerations);
    if (Status != Ok)
        return;
    ok(GdipGetFamilyName(Family, Found, LANG_NEUTRAL) == Ok, "%s: no name\n", wine_dbgstr_w(Name));
    ok(!lstrcmpW(Found, Expected), "%s: found %s\n", wine_dbgstr_w(Name), wine_dbgstr_w(Found));
    GdipDeleteFontFamily(Family);
}

static VOID
CheckFont(HDC hdc, PCWSTR Name)
{
    LOGFONTW LogFont = { 0 };
    GpFont *Font = NULL;
    GpStatus Status;

    LogFont.lfHeight = -12;
    LogFont.lfWeight = FW_NORMAL;
    lstrcpynW(LogFont.lfFaceName, Name, LF_FACESIZE);
    g_Enumerations = 0;
    Status = GdipCreateFontFromLogfontW(hdc, &LogFont, &Font);
    ok(Status == Ok, "%s: status %d\n", wine_dbgstr_w(Name), Status);
    ok(g_Enumerations == 0, "%s: a font enumerated the fonts %ld times\n", wine_dbgstr_w(Name), g_Enumerations);
    if (Font)
        GdipDeleteFont(Font);
}

START_TEST(FontFamilyLookup)
{
    static const WCHAR Missing[] = L"LiberNT Missing Family";
    struct GdiplusStartupInput Input = { 1 };
    GpFontCollection *Collection = NULL;
    GpFontFamily *Families[4] = { NULL }, *Family = NULL;
    ULONG_PTR Token;
    INT Count = 0, i;
    UINT Patched;
    HDC hdc;

    ok(GdiplusStartup(&Token, &Input, NULL) == Ok, "GdiplusStartup failed\n");
    ok(GdipNewInstalledFontCollection(&Collection) == Ok, "No installed fonts\n");
    ok(GdipGetFontCollectionFamilyList(Collection, ARRAYSIZE(Families), Families, &Count) == Ok, "No families\n");
    ok(Count > 0, "%d families\n", Count);

    g_EnumFamilies = (ENUM_FAMILIES)GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "EnumFontFamiliesW");
    Patched = PatchImport(GetModuleHandleW(L"gdiplus.dll"), (PVOID)g_EnumFamilies, (PVOID)HookEnumFamilies);
    if (!Patched)
        skip("gdiplus does not import EnumFontFamiliesW: enumerations are not counted\n");

    hdc = CreateCompatibleDC(NULL);
    for (i = 0; i < Count; i++)
    {
        WCHAR Name[LF_FACESIZE], Upper[LF_FACESIZE];

        if (GdipGetFamilyName(Families[i], Name, LANG_NEUTRAL) != Ok)
            continue;
        lstrcpyW(Upper, Name);
        CharUpperW(Upper);
        CheckFamily(Name, Name);
        CheckFamily(Upper, Name);
        CheckFont(hdc, Name);
    }
    DeleteDC(hdc);

    ok(GdipCreateFontFamilyFromName(Missing, NULL, &Family) == FontFamilyNotFound, "A missing family was found\n");
    ok(Family == NULL, "Family %p\n", Family);

    if (Patched)
        PatchImport(GetModuleHandleW(L"gdiplus.dll"), (PVOID)HookEnumFamilies, (PVOID)g_EnumFamilies);
    GdiplusShutdown(Token);
}
