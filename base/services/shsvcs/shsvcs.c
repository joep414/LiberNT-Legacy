/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS Shell
 * FILE:             base/services/shsvcs/shsvcs.c
 * PURPOSE:          ReactOS Shell Services
 * PROGRAMMER:       Giannis Adamopoulos
 */

/* INCLUDES *****************************************************************/

#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <strsafe.h>
#include <wine/debug.h>

WINE_DEFAULT_DEBUG_CHANNEL(shsvcs);

/* FUNCTIONS *****************************************************************/

HRESULT WINAPI DllInstall(BOOL bInstall, LPCWSTR cmdline)
{
    return S_OK;
}

HRESULT WINAPI DllRegisterServer(VOID)
{
    return S_OK;
}

HRESULT WINAPI DllUnregisterServer(VOID)
{
    return S_OK;
}

HRESULT WINAPI DllCanUnloadNow(VOID)
{
    return S_OK;
}

HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID *ppv)
{
    TRACE("%s %s %p\n", debugstr_guid(rclsid), debugstr_guid(riid), ppv);
    return CLASS_E_CLASSNOTAVAILABLE;
}

/* Makes the name under which a program registers its running hardware event handler, one for each session.
 * The event handler must be given but, as in Windows, is not part of the name. */
HRESULT WINAPI CreateHardwareEventMoniker(REFCLSID clsid, LPCWSTR event_handler, IMoniker **moniker)
{
    IMoniker *class_moniker, *item_moniker;
    WCHAR item[32];
    DWORD session;
    HRESULT hr;

    TRACE("%s %s %p\n", debugstr_guid(clsid), debugstr_w(event_handler), moniker);

    if (!clsid || !event_handler || !*event_handler || !moniker)
        return E_INVALIDARG;
    *moniker = NULL;

    if (!ProcessIdToSessionId(GetCurrentProcessId(), &session))
        return HRESULT_FROM_WIN32(GetLastError());
    StringCchPrintfW(item, ARRAYSIZE(item), L"session:%lu", session);

    hr = CreateClassMoniker(clsid, &class_moniker);
    if (FAILED(hr))
        return hr;
    hr = CreateItemMoniker(L"!", item, &item_moniker);
    if (SUCCEEDED(hr))
    {
        hr = CreateGenericComposite(class_moniker, item_moniker, moniker);
        IMoniker_Release(item_moniker);
    }
    IMoniker_Release(class_moniker);
    return hr;
}

BOOL WINAPI
DllMain(HINSTANCE hinstDLL,
        DWORD fdwReason,
        LPVOID lpvReserved)
{
    switch (fdwReason)
    {
        case DLL_PROCESS_ATTACH:
            DisableThreadLibraryCalls(hinstDLL);
            break;

        case DLL_PROCESS_DETACH:
            break;
    }

    return TRUE;
}
