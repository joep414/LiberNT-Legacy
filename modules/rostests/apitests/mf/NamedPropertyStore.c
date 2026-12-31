/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     CreateNamedPropertyStore
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <mfidl.h>
#include <propsys.h>
#include <propidl.h>
#include <oleauto.h>

START_TEST(NamedPropertyStore)
{
    HRESULT (WINAPI *pCreateNamedPropertyStore)(INamedPropertyStore **);
    INamedPropertyStore *Store;
    IPropertyStore *Other;
    PROPVARIANT Value;
    DWORD Count;
    BSTR Name;
    HRESULT hr;

    pCreateNamedPropertyStore = (void *)GetProcAddress(LoadLibraryW(L"mf.dll"), "CreateNamedPropertyStore");
    if (!pCreateNamedPropertyStore)
    {
        skip("No CreateNamedPropertyStore\n");
        return;
    }

    hr = pCreateNamedPropertyStore(&Store);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    hr = INamedPropertyStore_QueryInterface(Store, &IID_IPropertyStore, (void **)&Other);
    ok_hex(hr, E_NOINTERFACE);

    Count = 5;
    hr = INamedPropertyStore_GetNameCount(Store, &Count);
    ok_hex(hr, S_OK);
    ok_long(Count, 0);

    Value.vt = VT_UI4;
    hr = INamedPropertyStore_GetNamedValue(Store, L"One", &Value);
    ok_hex(hr, S_FALSE);
    ok_int(Value.vt, VT_EMPTY);

    Value.vt = VT_UI4;
    Value.ulVal = 1;
    hr = INamedPropertyStore_SetNamedValue(Store, L"One", &Value);
    ok_hex(hr, S_OK);
    Value.vt = VT_LPWSTR;
    Value.pwszVal = (WCHAR *)L"text";
    hr = INamedPropertyStore_SetNamedValue(Store, L"Two", &Value);
    ok_hex(hr, S_OK);

    /* Names differ by case, and the store has its own copies. It clears what the variant held before. */
    PropVariantInit(&Value);
    hr = INamedPropertyStore_GetNamedValue(Store, L"one", &Value);
    ok_hex(hr, S_FALSE);
    hr = INamedPropertyStore_GetNamedValue(Store, L"One", &Value);
    ok_hex(hr, S_OK);
    ok_int(Value.vt, VT_UI4);
    ok_long(Value.ulVal, 1);
    hr = INamedPropertyStore_GetNamedValue(Store, L"Two", &Value);
    ok_hex(hr, S_OK);
    ok_int(Value.vt, VT_LPWSTR);
    if (Value.vt == VT_LPWSTR)
        ok_wstr(Value.pwszVal, L"text");
    PropVariantClear(&Value);

    /* An empty value does not remove the name */
    PropVariantInit(&Value);
    hr = INamedPropertyStore_SetNamedValue(Store, L"One", &Value);
    ok_hex(hr, S_OK);
    hr = INamedPropertyStore_GetNameCount(Store, &Count);
    ok_hex(hr, S_OK);
    ok_long(Count, 2);

    Name = NULL;
    hr = INamedPropertyStore_GetNameAt(Store, 1, &Name);
    ok_hex(hr, S_OK);
    ok(Name != NULL, "No name\n");
    SysFreeString(Name);
    hr = INamedPropertyStore_GetNameAt(Store, 2, &Name);
    ok_hex(hr, E_INVALIDARG);

    ok_long(INamedPropertyStore_Release(Store), 0);
}
