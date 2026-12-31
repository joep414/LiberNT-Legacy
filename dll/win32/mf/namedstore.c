/*
 * PROJECT:     LiberNT Media Foundation
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Property store with names for keys
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#define COBJMACROS

#include "mf_private.h"

#include <propsys.h>

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(mfplat);

struct named_value
{
    BSTR name;
    PROPVARIANT value;
};

struct named_store
{
    INamedPropertyStore INamedPropertyStore_iface;
    LONG refcount;
    CRITICAL_SECTION cs;
    struct named_value *values;
    size_t count;
    size_t capacity;
};

static struct named_store *impl_from_INamedPropertyStore(INamedPropertyStore *iface)
{
    return CONTAINING_RECORD(iface, struct named_store, INamedPropertyStore_iface);
}

static HRESULT WINAPI named_store_QueryInterface(INamedPropertyStore *iface, REFIID riid, void **obj)
{
    if (IsEqualIID(riid, &IID_INamedPropertyStore)
            || IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
        INamedPropertyStore_AddRef(iface);
        return S_OK;
    }

    WARN("Unsupported %s.\n", debugstr_guid(riid));
    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI named_store_AddRef(INamedPropertyStore *iface)
{
    struct named_store *store = impl_from_INamedPropertyStore(iface);
    return InterlockedIncrement(&store->refcount);
}

static ULONG WINAPI named_store_Release(INamedPropertyStore *iface)
{
    struct named_store *store = impl_from_INamedPropertyStore(iface);
    ULONG refcount = InterlockedDecrement(&store->refcount);
    size_t i;

    if (!refcount)
    {
        for (i = 0; i < store->count; ++i)
        {
            SysFreeString(store->values[i].name);
            PropVariantClear(&store->values[i].value);
        }
        free(store->values);
        DeleteCriticalSection(&store->cs);
        free(store);
    }

    return refcount;
}

/* Names are case sensitive. */
static struct named_value *named_store_find(struct named_store *store, const WCHAR *name)
{
    size_t i;

    for (i = 0; i < store->count; ++i)
    {
        if (!wcscmp(store->values[i].name, name))
            return &store->values[i];
    }

    return NULL;
}

static HRESULT WINAPI named_store_GetNamedValue(INamedPropertyStore *iface, const WCHAR *name, PROPVARIANT *value)
{
    struct named_store *store = impl_from_INamedPropertyStore(iface);
    struct named_value *entry;
    HRESULT hr = S_FALSE;

    TRACE("%p, %s, %p.\n", iface, debugstr_w(name), value);

    if (!name || !value)
        return E_INVALIDARG;

    PropVariantInit(value);

    EnterCriticalSection(&store->cs);
    if ((entry = named_store_find(store, name)))
        hr = PropVariantCopy(value, &entry->value);
    LeaveCriticalSection(&store->cs);

    return hr;
}

static HRESULT WINAPI named_store_SetNamedValue(INamedPropertyStore *iface, const WCHAR *name, REFPROPVARIANT value)
{
    struct named_store *store = impl_from_INamedPropertyStore(iface);
    struct named_value *entry;
    PROPVARIANT copy;
    HRESULT hr;

    TRACE("%p, %s, %s.\n", iface, debugstr_w(name), debugstr_propvar(value));

    if (!name || !value)
        return E_INVALIDARG;

    PropVariantInit(&copy);
    if (FAILED(hr = PropVariantCopy(&copy, value)))
        return hr;

    EnterCriticalSection(&store->cs);

    if ((entry = named_store_find(store, name)))
    {
        PropVariantClear(&entry->value);
        entry->value = copy;
    }
    else if (mf_array_reserve((void **)&store->values, &store->capacity, store->count + 1, sizeof(*store->values))
            && (store->values[store->count].name = SysAllocString(name)))
    {
        store->values[store->count++].value = copy;
    }
    else
    {
        PropVariantClear(&copy);
        hr = E_OUTOFMEMORY;
    }

    LeaveCriticalSection(&store->cs);

    return hr;
}

static HRESULT WINAPI named_store_GetNameCount(INamedPropertyStore *iface, DWORD *count)
{
    struct named_store *store = impl_from_INamedPropertyStore(iface);

    TRACE("%p, %p.\n", iface, count);

    if (!count)
        return E_INVALIDARG;

    EnterCriticalSection(&store->cs);
    *count = store->count;
    LeaveCriticalSection(&store->cs);

    return S_OK;
}

static HRESULT WINAPI named_store_GetNameAt(INamedPropertyStore *iface, DWORD index, BSTR *name)
{
    struct named_store *store = impl_from_INamedPropertyStore(iface);
    HRESULT hr = S_OK;

    TRACE("%p, %lu, %p.\n", iface, index, name);

    if (!name)
        return E_INVALIDARG;

    EnterCriticalSection(&store->cs);
    if (index >= store->count)
        hr = E_INVALIDARG;
    else if (!(*name = SysAllocString(store->values[index].name)))
        hr = E_OUTOFMEMORY;
    LeaveCriticalSection(&store->cs);

    return hr;
}

static const INamedPropertyStoreVtbl named_store_vtbl =
{
    named_store_QueryInterface,
    named_store_AddRef,
    named_store_Release,
    named_store_GetNamedValue,
    named_store_SetNamedValue,
    named_store_GetNameCount,
    named_store_GetNameAt,
};

/***********************************************************************
 *      CreateNamedPropertyStore (mf.@)
 */
HRESULT WINAPI CreateNamedPropertyStore(INamedPropertyStore **store)
{
    struct named_store *object;

    TRACE("%p.\n", store);

    if (!store)
        return E_POINTER;

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;

    object->INamedPropertyStore_iface.lpVtbl = &named_store_vtbl;
    object->refcount = 1;
    InitializeCriticalSection(&object->cs);

    *store = &object->INamedPropertyStore_iface;

    return S_OK;
}
