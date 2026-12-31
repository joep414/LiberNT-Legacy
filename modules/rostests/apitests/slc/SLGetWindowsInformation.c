/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the queries for Windows policy values in slc.dll
 */

#include <apitest.h>
#include <winreg.h>

#define VALUE_NOT_FOUND     ((HRESULT)0xC004F012)
#define DATATYPE_MISMATCHED ((HRESULT)0xC004F01E)
#define EMPTY_NAME          ((HRESULT)0xD000000D)
#define UNTOUCHED           0xA5A5A5A5

static HRESULT (WINAPI *pGetInformation)(PCWSTR, UINT *, UINT *, PBYTE *);
static HRESULT (WINAPI *pGetInformationDword)(PCWSTR, DWORD *);

static void Test_Dword(PCWSTR Name, HRESULT Expected, DWORD ExpectedValue)
{
    UINT Type = UNTOUCHED, Size = UNTOUCHED;
    DWORD Value = UNTOUCHED;
    PBYTE Data = NULL;
    HRESULT Result;

    Result = pGetInformationDword(Name, &Value);
    ok(Result == Expected, "%S: result 0x%lx\n", Name, Result);
    ok(Value == ExpectedValue, "%S: value 0x%lx\n", Name, Value);

    Result = pGetInformation(Name, &Type, &Size, &Data);
    ok(Result == Expected, "%S: result 0x%lx\n", Name, Result);
    if (Expected != S_OK)
    {
        ok(Type == UNTOUCHED && Size == UNTOUCHED && !Data, "%S: failed query wrote its output\n", Name);
        return;
    }
    ok(Type == REG_DWORD && Size == sizeof(DWORD), "%S: type %u, size %u\n", Name, Type, Size);
    ok(Data && *(PDWORD)Data == ExpectedValue, "%S: wrong data\n", Name);
    LocalFree(Data);
}

START_TEST(SLGetWindowsInformation)
{
    static const WCHAR Languages[] = L"Kernel-MUI-Language-Allowed";
    HMODULE Module = LoadLibraryW(L"slc.dll");
    UINT Size, Type = UNTOUCHED;
    PBYTE Data = NULL;
    HRESULT Result;
    DWORD Value;

    ok(Module != NULL, "slc.dll did not load\n");
    pGetInformation = (PVOID)GetProcAddress(Module, "SLGetWindowsInformation");
    pGetInformationDword = (PVOID)GetProcAddress(Module, "SLGetWindowsInformationDWORD");
    ok(pGetInformation && pGetInformationDword, "the functions are missing\n");
    if (!pGetInformation || !pGetInformationDword)
        return;

    Test_Dword(L"WMPPlayer-HMEAllowed", S_OK, 1);
    Test_Dword(L"Microsoft-Windows-Core-AllowMultiMon", S_OK, 1);
    Test_Dword(L"No-Such-Policy", VALUE_NOT_FOUND, UNTOUCHED);
    Test_Dword(L"", EMPTY_NAME, UNTOUCHED);

    ok(pGetInformationDword(NULL, &Value) == E_INVALIDARG, "accepted no name\n");
    ok(pGetInformationDword(Languages, NULL) == E_INVALIDARG, "accepted no output\n");
    ok(pGetInformation(NULL, &Type, &Size, &Data) == E_INVALIDARG, "accepted no name\n");
    ok(pGetInformation(Languages, &Type, NULL, &Data) == E_INVALIDARG, "accepted no size\n");
    ok(pGetInformation(Languages, &Type, &Size, NULL) == E_INVALIDARG, "accepted no data pointer\n");

    Result = pGetInformationDword(Languages, &Value);
    ok(Result == DATATYPE_MISMATCHED, "text as a number gave 0x%lx\n", Result);
    Result = pGetInformation(Languages, NULL, &Size, &Data);
    ok(Result == S_OK, "result 0x%lx\n", Result);
    if (Result == S_OK)
    {
        ok(Size == sizeof(L"EMPTY") && !memcmp(Data, L"EMPTY", Size), "size %u, %S\n", Size, (PWSTR)Data);
        LocalFree(Data);
    }
}
