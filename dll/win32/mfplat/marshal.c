/*
 * PROJECT:     LiberNT Media Foundation Platform
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Lets other threads of the process use an object directly.
 *              Players keep sessions and topologies in the global interface
 *              table and get them back in another apartment.
 *              Built into each library that has such objects.
 */

#include <stdarg.h>
#include <stdlib.h>

#define COBJMACROS
#include "windef.h"
#include "winbase.h"
#include "ole2.h"

#include "wine/debug.h"

#include "marshal.h"

WINE_DEFAULT_DEBUG_CHANNEL(mfplat);

struct marshaler
{
    IMarshal IMarshal_iface;
    LONG refcount;
    IUnknown *object;
    IMarshal *free_threaded;
};

static struct marshaler *impl_from_IMarshal(IMarshal *iface)
{
    return CONTAINING_RECORD(iface, struct marshaler, IMarshal_iface);
}

static HRESULT WINAPI marshaler_QueryInterface(IMarshal *iface, REFIID riid, void **out)
{
    struct marshaler *marshaler = impl_from_IMarshal(iface);

    if (IsEqualIID(riid, &IID_IMarshal))
    {
        *out = iface;
        IMarshal_AddRef(iface);
        return S_OK;
    }

    return IUnknown_QueryInterface(marshaler->object, riid, out);
}

static ULONG WINAPI marshaler_AddRef(IMarshal *iface)
{
    return InterlockedIncrement(&impl_from_IMarshal(iface)->refcount);
}

static ULONG WINAPI marshaler_Release(IMarshal *iface)
{
    struct marshaler *marshaler = impl_from_IMarshal(iface);
    ULONG refcount = InterlockedDecrement(&marshaler->refcount);

    if (!refcount)
    {
        IMarshal_Release(marshaler->free_threaded);
        IUnknown_Release(marshaler->object);
        free(marshaler);
    }

    return refcount;
}

static HRESULT WINAPI marshaler_GetUnmarshalClass(IMarshal *iface, REFIID riid, void *object, DWORD context,
        void *context_data, DWORD flags, CLSID *clsid)
{
    return IMarshal_GetUnmarshalClass(impl_from_IMarshal(iface)->free_threaded, riid, object, context,
            context_data, flags, clsid);
}

static HRESULT WINAPI marshaler_GetMarshalSizeMax(IMarshal *iface, REFIID riid, void *object, DWORD context,
        void *context_data, DWORD flags, DWORD *size)
{
    return IMarshal_GetMarshalSizeMax(impl_from_IMarshal(iface)->free_threaded, riid, object, context,
            context_data, flags, size);
}

static HRESULT WINAPI marshaler_MarshalInterface(IMarshal *iface, IStream *stream, REFIID riid, void *object,
        DWORD context, void *context_data, DWORD flags)
{
    return IMarshal_MarshalInterface(impl_from_IMarshal(iface)->free_threaded, stream, riid, object, context,
            context_data, flags);
}

static HRESULT WINAPI marshaler_UnmarshalInterface(IMarshal *iface, IStream *stream, REFIID riid, void **out)
{
    return IMarshal_UnmarshalInterface(impl_from_IMarshal(iface)->free_threaded, stream, riid, out);
}

static HRESULT WINAPI marshaler_ReleaseMarshalData(IMarshal *iface, IStream *stream)
{
    return IMarshal_ReleaseMarshalData(impl_from_IMarshal(iface)->free_threaded, stream);
}

static HRESULT WINAPI marshaler_DisconnectObject(IMarshal *iface, DWORD reserved)
{
    return IMarshal_DisconnectObject(impl_from_IMarshal(iface)->free_threaded, reserved);
}

static const IMarshalVtbl marshaler_vtbl =
{
    marshaler_QueryInterface,
    marshaler_AddRef,
    marshaler_Release,
    marshaler_GetUnmarshalClass,
    marshaler_GetMarshalSizeMax,
    marshaler_MarshalInterface,
    marshaler_UnmarshalInterface,
    marshaler_ReleaseMarshalData,
    marshaler_DisconnectObject,
};

HRESULT mf_create_marshaler(void *object, void **out)
{
    struct marshaler *marshaler;
    IUnknown *free_threaded;
    HRESULT hr;

    *out = NULL;

    if (!(marshaler = malloc(sizeof(*marshaler))))
        return E_OUTOFMEMORY;

    if (SUCCEEDED(hr = CoCreateFreeThreadedMarshaler(NULL, &free_threaded)))
    {
        hr = IUnknown_QueryInterface(free_threaded, &IID_IMarshal, (void **)&marshaler->free_threaded);
        IUnknown_Release(free_threaded);
    }

    if (FAILED(hr))
    {
        free(marshaler);
        return hr;
    }

    marshaler->IMarshal_iface.lpVtbl = &marshaler_vtbl;
    marshaler->refcount = 1;
    IUnknown_AddRef(marshaler->object = object);

    TRACE("Created marshaler %p for %p.\n", marshaler, object);

    *out = &marshaler->IMarshal_iface;
    return S_OK;
}
