/*
 * PROJECT:     LiberNT Media Foundation
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Entry points that are not implemented. They fail instead of
 *              raising an exception, because media players link to them and go
 *              on without the feature.
 */

#include <stdarg.h>

#define COBJMACROS
#include "windef.h"
#include "winbase.h"
#include "mfidl.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(mfplat);

static HRESULT refuse(const char *function, void **object)
{
    FIXME("%s is not implemented.\n", function);

    if (!object)
        return E_POINTER;

    *object = NULL;
    return E_NOTIMPL;
}

HRESULT WINAPI MFCreateASFContentInfo(void **info)
{
    return refuse(__func__, info);
}

HRESULT WINAPI MFCreateASFMediaSinkActivate(const WCHAR *filename, void *info, void **activate)
{
    return refuse(__func__, activate);
}

HRESULT WINAPI MFCreateASFProfile(void **profile)
{
    return refuse(__func__, profile);
}

HRESULT WINAPI MFCreateASFProfileFromPresentationDescriptor(IMFPresentationDescriptor *descriptor, void **profile)
{
    return refuse(__func__, profile);
}

HRESULT WINAPI MFCreateCredentialCache(IMFNetCredentialCache **cache)
{
    return refuse(__func__, (void **)cache);
}

HRESULT WINAPI MFCreateNetSchemePlugin(const IID *const riid, void **plugin)
{
    return refuse(__func__, plugin);
}

HRESULT WINAPI MFCreateProxyLocator(const WCHAR *protocol, IPropertyStore *configuration, IMFNetProxyLocator **locator)
{
    return refuse(__func__, (void **)locator);
}

HRESULT WINAPI MFCreateRemoteDesktopPlugin(IMFRemoteDesktopPlugin **plugin)
{
    return refuse(__func__, (void **)plugin);
}

HRESULT WINAPI MFCreateWMAEncoderActivate(IMFMediaType *type, void *configuration, void **activate)
{
    return refuse(__func__, activate);
}

HRESULT WINAPI MFCreateWMVEncoderActivate(IMFMediaType *type, void *configuration, void **activate)
{
    return refuse(__func__, activate);
}
