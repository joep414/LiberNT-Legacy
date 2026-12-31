/*
 * PROJECT:     LiberNT Windows Media DRM SDK
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Refuses every request, as Windows 11 does. Programs that link to
 *              this library load and play unprotected files; protected files
 *              stay closed.
 */

#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <nserror.h>

#ifndef NS_E_DRM_UNABLE_TO_INITIALIZE
#define NS_E_DRM_UNABLE_TO_INITIALIZE ((HRESULT)0xC00D271DL)
#endif

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, PVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(Instance);
    return TRUE;
}

HRESULT WINAPI DllCanUnloadNow(void)
{
    return S_OK;
}

HRESULT WINAPI DllGetClassObject(REFCLSID Clsid, REFIID Iid, PVOID *Object)
{
    return NS_E_DRM_UNABLE_TO_INITIALIZE;
}

HRESULT WINAPI WMDRMStartup(void)
{
    return NS_E_DRM_UNABLE_TO_INITIALIZE;
}

HRESULT WINAPI WMDRMCreateProvider(PVOID *Provider)
{
    return NS_E_DRM_UNABLE_TO_INITIALIZE;
}
