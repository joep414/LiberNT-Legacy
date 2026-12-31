/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test for CreateHardwareEventMoniker
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>
#include <strsafe.h>

static const CLSID CLSID_TestHandler =
    { 0x91778246, 0x9be4, 0x4713, { 0xa6, 0x51, 0xe8, 0x33, 0xb8, 0x53, 0xcc, 0x30 } };
static const CLSID CLSID_OtherHandler =
    { 0x91778246, 0x9be4, 0x4713, { 0xa6, 0x51, 0xe8, 0x33, 0xb8, 0x53, 0xcc, 0x31 } };

static HRESULT (WINAPI *pCreateHardwareEventMoniker)(REFCLSID, LPCWSTR, IMoniker **);

static IMoniker *
CreateExpected(void)
{
    IMoniker *Class = NULL, *Item = NULL, *Composite = NULL;
    WCHAR Name[32];
    DWORD Session = 0;

    ProcessIdToSessionId(GetCurrentProcessId(), &Session);
    StringCchPrintfW(Name, ARRAYSIZE(Name), L"session:%lu", Session);
    if (SUCCEEDED(CreateClassMoniker(&CLSID_TestHandler, &Class)) &&
        SUCCEEDED(CreateItemMoniker(L"!", Name, &Item)))
    {
        CreateGenericComposite(Class, Item, &Composite);
    }
    if (Item)
        IMoniker_Release(Item);
    if (Class)
        IMoniker_Release(Class);
    return Composite;
}

static void
TestName(IMoniker *Moniker)
{
    WCHAR Expected[96];
    LPOLESTR Name = NULL;
    DWORD Session = 0;
    IBindCtx *Context;
    HRESULT hr;

    hr = CreateBindCtx(0, &Context);
    ok(hr == S_OK, "CreateBindCtx returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    ProcessIdToSessionId(GetCurrentProcessId(), &Session);
    StringCchPrintfW(Expected, ARRAYSIZE(Expected),
                     L"clsid:91778246-9BE4-4713-A651-E833B853CC30:!session:%lu", Session);
    hr = IMoniker_GetDisplayName(Moniker, Context, NULL, &Name);
    ok(hr == S_OK, "GetDisplayName returned 0x%lx\n", hr);
    if (hr == S_OK)
    {
        ok(!lstrcmpiW(Name, Expected), "Name is %ls, expected %ls\n", Name, Expected);
        CoTaskMemFree(Name);
    }
    IBindCtx_Release(Context);
}

static void
TestRunningObject(IMoniker *Moniker, IMoniker *Same, IMoniker *Other)
{
    IRunningObjectTable *Table;
    IUnknown *Object = NULL;
    DWORD Cookie = 0;
    HRESULT hr;

    hr = GetRunningObjectTable(0, &Table);
    ok(hr == S_OK, "GetRunningObjectTable returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;

    /* A player registers its handler under the moniker, for the shell to find */
    hr = IRunningObjectTable_Register(Table, ROTFLAGS_REGISTRATIONKEEPSALIVE, (IUnknown *)Same, Moniker, &Cookie);
    ok(hr == S_OK, "Register returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IRunningObjectTable_IsRunning(Table, Same);
        ok(hr == S_OK, "IsRunning returned 0x%lx\n", hr);
        hr = IRunningObjectTable_IsRunning(Table, Other);
        ok(hr == S_FALSE, "IsRunning returned 0x%lx\n", hr);
        hr = IRunningObjectTable_GetObject(Table, Same, &Object);
        ok(hr == S_OK, "GetObject returned 0x%lx\n", hr);
        if (Object)
            IUnknown_Release(Object);
        hr = IRunningObjectTable_Revoke(Table, Cookie);
        ok(hr == S_OK, "Revoke returned 0x%lx\n", hr);
    }
    IRunningObjectTable_Release(Table);
}

START_TEST(CreateHardwareEventMoniker)
{
    IMoniker *Moniker = NULL, *Second = NULL, *Other = NULL, *Expected;
    WCHAR Long[600];
    HMODULE Module;
    HRESULT hr;
    ULONG Index;

    Module = LoadLibraryW(L"shsvcs.dll");
    ok(Module != NULL, "Cannot load shsvcs.dll: %lu\n", GetLastError());
    if (!Module)
        return;
    pCreateHardwareEventMoniker = (void *)GetProcAddress(Module, "CreateHardwareEventMoniker");
    ok(pCreateHardwareEventMoniker != NULL, "CreateHardwareEventMoniker is not exported\n");
    if (!pCreateHardwareEventMoniker)
        return;

    hr = CoInitialize(NULL);
    ok(hr == S_OK, "CoInitialize returned 0x%lx\n", hr);

    hr = pCreateHardwareEventMoniker(&CLSID_TestHandler, L"VideoHandler", &Moniker);
    ok(hr == S_OK, "returned 0x%lx\n", hr);
    ok(Moniker != NULL, "No moniker\n");
    hr = pCreateHardwareEventMoniker(&CLSID_TestHandler, L"MusicHandler", &Second);
    ok(hr == S_OK, "returned 0x%lx\n", hr);
    hr = pCreateHardwareEventMoniker(&CLSID_OtherHandler, L"VideoHandler", &Other);
    ok(hr == S_OK, "returned 0x%lx\n", hr);
    Expected = CreateExpected();
    ok(Expected != NULL, "Cannot create the expected moniker\n");

    if (Moniker && Second && Other && Expected)
    {
        TestName(Moniker);
        hr = IMoniker_IsEqual(Moniker, Expected);
        ok(hr == S_OK, "The moniker differs from the expected one: 0x%lx\n", hr);
        hr = IMoniker_IsEqual(Moniker, Second);
        ok(hr == S_OK, "The event handler changed the moniker: 0x%lx\n", hr);
        hr = IMoniker_IsEqual(Moniker, Other);
        ok(hr == S_FALSE, "The class did not change the moniker: 0x%lx\n", hr);
        TestRunningObject(Moniker, Expected, Other);
    }
    if (Expected)
        IMoniker_Release(Expected);
    if (Other)
        IMoniker_Release(Other);
    if (Second)
        IMoniker_Release(Second);
    if (Moniker)
        IMoniker_Release(Moniker);

    Moniker = (IMoniker *)(ULONG_PTR)0xdeadbeef;
    hr = pCreateHardwareEventMoniker(&CLSID_TestHandler, L"", &Moniker);
    ok(hr == E_INVALIDARG, "returned 0x%lx\n", hr);
    ok(Moniker == (IMoniker *)(ULONG_PTR)0xdeadbeef, "Moniker is %p\n", Moniker);

    Moniker = (IMoniker *)(ULONG_PTR)0xdeadbeef;
    hr = pCreateHardwareEventMoniker(&CLSID_TestHandler, NULL, &Moniker);
    ok(hr == E_INVALIDARG, "returned 0x%lx\n", hr);
    ok(Moniker == (IMoniker *)(ULONG_PTR)0xdeadbeef, "Moniker is %p\n", Moniker);

    for (Index = 0; Index < ARRAYSIZE(Long) - 1; Index++)
        Long[Index] = L'a';
    Long[Index] = UNICODE_NULL;
    Moniker = NULL;
    hr = pCreateHardwareEventMoniker(&CLSID_TestHandler, Long, &Moniker);
    ok(hr == S_OK, "returned 0x%lx\n", hr);
    ok(Moniker != NULL, "No moniker\n");
    if (hr == S_OK && Moniker)
        IMoniker_Release(Moniker);

    CoUninitialize();
}
