/*
 * PROJECT:     LiberNT Media Foundation Platform
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Platform helpers that media players call without a public header
 */

#include <stdarg.h>

#define COBJMACROS
#include "windef.h"
#include "winbase.h"
#include "winreg.h"
#include "ole2.h"
#include "propvarutil.h"
#include "mferror.h"
#include "bcrypt.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(mfplat);

/***********************************************************************
 *      CopyPropVariant (mfplat.@)
 *
 * Copies src over dst, which is not cleared first, and converts the copy to
 * the expected type. A copy that does not convert is left in dst.
 */
HRESULT WINAPI CopyPropVariant(PROPVARIANT *dst, const PROPVARIANT *src, VARTYPE expected)
{
    PROPVARIANT converted;
    HRESULT hr;

    TRACE("%p, %p, %#x.\n", dst, src, expected);

    if (!dst || !src)
        return E_INVALIDARG;

    if (FAILED(hr = PropVariantCopy(dst, src)) || dst->vt == expected)
        return hr;

    if (expected == VT_EMPTY)
        return MF_E_PROPERTY_TYPE_NOT_SUPPORTED;

    PropVariantInit(&converted);
    if (FAILED(PropVariantChangeType(&converted, dst, 0, expected)))
        return MF_E_PROPERTY_TYPE_NOT_SUPPORTED;

    PropVariantClear(dst);
    *dst = converted;
    return S_OK;
}

/***********************************************************************
 *      DestroyPropVariant (mfplat.@)
 */
HRESULT WINAPI DestroyPropVariant(PROPVARIANT *value)
{
    TRACE("%p.\n", value);

    return PropVariantClear(value);
}

/***********************************************************************
 *      MFCreateGuid (mfplat.@)
 */
HRESULT WINAPI MFCreateGuid(GUID *guid)
{
    TRACE("%p.\n", guid);

    return CoCreateGuid(guid);
}

/***********************************************************************
 *      MFGetRandomNumber (mfplat.@)
 */
HRESULT WINAPI MFGetRandomNumber(BYTE *buffer, DWORD size)
{
    TRACE("%p, %lu.\n", buffer, size);

    if (!buffer || !size)
        return E_INVALIDARG;

    if (BCryptGenRandom(NULL, buffer, size, BCRYPT_USE_SYSTEM_PREFERRED_RNG))
        return E_FAIL;

    return S_OK;
}

/***********************************************************************
 *      MFPlatformLittleEndian (mfplat.@)
 */
BOOL WINAPI MFPlatformLittleEndian(void)
{
    return TRUE;
}

/***********************************************************************
 *      MFGetPlatform (mfplat.@)
 *
 * There is no platform object. Callers then use their own defaults instead
 * of asking for configuration values.
 */
void * WINAPI MFGetPlatform(void)
{
    TRACE("\n");

    return NULL;
}

/***********************************************************************
 *      MFGetConfigurationDWORD (mfplat.@)
 *
 * No configuration is kept, so every value is reported as not set.
 */
HRESULT WINAPI MFGetConfigurationDWORD(HKEY root, const WCHAR *name, DWORD *value)
{
    TRACE("%p, %s, %p.\n", root, debugstr_w(name), value);

    if (!name || !value)
        return E_INVALIDARG;

    *value = 0;
    return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
}

/***********************************************************************
 *      MFGetConfigurationStore (mfplat.@)
 */
HRESULT WINAPI MFGetConfigurationStore(HKEY root, const WCHAR *name, DWORD flags, void **store)
{
    TRACE("%p, %s, %#lx, %p.\n", root, debugstr_w(name), flags, store);

    if (!store)
        return E_INVALIDARG;

    *store = NULL;
    return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
}
