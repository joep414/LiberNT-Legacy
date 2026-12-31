/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Platform helpers that have no public header
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#include <apitest.h>
#include <objbase.h>
#include <propidl.h>
#include <mferror.h>

static HRESULT (WINAPI *pCopyPropVariant)(PROPVARIANT *, const PROPVARIANT *, VARTYPE);
static HRESULT (WINAPI *pDestroyPropVariant)(PROPVARIANT *);
static HRESULT (WINAPI *pMFGetConfigurationDWORD)(HKEY, LPCWSTR, DWORD *);
static HRESULT (WINAPI *pMFGetRandomNumber)(BYTE *, DWORD);

static void Test_Copy(void)
{
    static const VARTYPE Refused[] = { VT_EMPTY, VT_UNKNOWN };
    PROPVARIANT Source, Copy;
    UINT i;

    PropVariantInit(&Source);
    Source.vt = VT_LPWSTR;
    Source.pwszVal = (LPWSTR)L"42";

    ok_hex(pCopyPropVariant(NULL, &Source, VT_LPWSTR), E_INVALIDARG);

    PropVariantInit(&Copy);
    ok_hex(pCopyPropVariant(&Copy, &Source, VT_LPWSTR), S_OK);
    ok_int(Copy.vt, VT_LPWSTR);
    ok(Copy.pwszVal != Source.pwszVal, "The string is shared\n");
    ok_wstr(Copy.pwszVal, L"42");
    ok_hex(pDestroyPropVariant(&Copy), S_OK);
    ok_int(Copy.vt, VT_EMPTY);

    /* Another type is converted */
    ok_hex(pCopyPropVariant(&Copy, &Source, VT_UI4), S_OK);
    ok_int(Copy.vt, VT_UI4);
    ok_int(Copy.ulVal, 42);

    /* What does not convert is still copied */
    for (i = 0; i < _countof(Refused); i++)
    {
        PropVariantInit(&Copy);
        ok_hex(pCopyPropVariant(&Copy, &Source, Refused[i]), 0xc00d36e8);
        ok_int(Copy.vt, VT_LPWSTR);
        pDestroyPropVariant(&Copy);
    }

    /* The old value is not looked at */
    PropVariantInit(&Source);
    Source.vt = VT_UI4;
    Source.ulVal = 7;
    Copy.vt = 99;
    ok_hex(pCopyPropVariant(&Copy, &Source, VT_UI4), S_OK);
    ok_int(Copy.vt, VT_UI4);
    ok_int(Copy.ulVal, 7);

    ok_hex(pCopyPropVariant(&Copy, &Source, VT_LPWSTR), S_OK);
    ok_int(Copy.vt, VT_LPWSTR);
    if (Copy.vt == VT_LPWSTR)
        ok_wstr(Copy.pwszVal, L"7");
    pDestroyPropVariant(&Copy);
}

START_TEST(PlatformHelpers)
{
    HMODULE Module = LoadLibraryW(L"mfplat.dll");
    BYTE Random[32] = { 0 };
    DWORD Value, i, Sum;

    pCopyPropVariant = (void *)GetProcAddress(Module, "CopyPropVariant");
    pDestroyPropVariant = (void *)GetProcAddress(Module, "DestroyPropVariant");
    pMFGetConfigurationDWORD = (void *)GetProcAddress(Module, "MFGetConfigurationDWORD");
    pMFGetRandomNumber = (void *)GetProcAddress(Module, "MFGetRandomNumber");

    if (pCopyPropVariant && pDestroyPropVariant)
        Test_Copy();
    else
        skip("No CopyPropVariant\n");

    if (pMFGetConfigurationDWORD)
    {
        Value = 5;
        ok_hex(pMFGetConfigurationDWORD(NULL, L"NoSuchKey\\NoSuchValue", &Value), HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
        ok_int(Value, 0);
    }
    else
        skip("No MFGetConfigurationDWORD\n");

    if (pMFGetRandomNumber)
    {
        ok_hex(pMFGetRandomNumber(NULL, 1), E_INVALIDARG);
        ok_hex(pMFGetRandomNumber(Random, 0), E_INVALIDARG);
        ok_hex(pMFGetRandomNumber(Random, sizeof(Random)), S_OK);
        for (i = Sum = 0; i < sizeof(Random); i++)
            Sum += Random[i];
        ok(Sum != 0, "Nothing was written\n");
    }
    else
        skip("No MFGetRandomNumber\n");

    /* Programs take its presence as an offer they can use */
    ok(!GetProcAddress(Module, "LFGetGlobalPool"), "LFGetGlobalPool is exported\n");
}
