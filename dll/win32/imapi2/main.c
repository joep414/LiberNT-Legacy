/*
 * PROJECT:     LiberNT Image Mastering API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Class factories and type library of version 2
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#include "imapi2_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(imapi);

LONG module_ref;

HRESULT get_type_info(REFGUID guid, ITypeInfo **info)
{
    ITypeLib *library;
    HRESULT hr;

    *info = NULL;
    if (FAILED(hr = LoadRegTypeLib(&LIBID_IMAPI2, 1, 0, LOCALE_SYSTEM_DEFAULT, &library)))
    {
        ERR("Failed to load the type library, hr %#lx.\n", hr);
        return hr;
    }

    hr = ITypeLib_GetTypeInfoOfGuid(library, guid, info);
    ITypeLib_Release(library);
    return hr;
}

struct class_factory
{
    IClassFactory IClassFactory_iface;
    const CLSID *clsid;
    HRESULT (*create)(REFIID iid, void **out);
};

static struct class_factory *impl_from_IClassFactory(IClassFactory *iface)
{
    return CONTAINING_RECORD(iface, struct class_factory, IClassFactory_iface);
}

static HRESULT WINAPI class_factory_QueryInterface(IClassFactory *iface, REFIID iid, void **out)
{
    if (!out)
        return E_POINTER;

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IClassFactory))
    {
        *out = iface;
        return S_OK;
    }

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI class_factory_AddRef(IClassFactory *iface)
{
    return 2;
}

static ULONG WINAPI class_factory_Release(IClassFactory *iface)
{
    return 1;
}

static HRESULT WINAPI class_factory_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID iid, void **out)
{
    TRACE("iface %p, outer %p, iid %s, out %p.\n", iface, outer, debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;
    *out = NULL;
    if (outer)
        return CLASS_E_NOAGGREGATION;
    return impl_from_IClassFactory(iface)->create(iid, out);
}

static HRESULT WINAPI class_factory_LockServer(IClassFactory *iface, BOOL lock)
{
    if (lock)
        InterlockedIncrement(&module_ref);
    else
        InterlockedDecrement(&module_ref);
    return S_OK;
}

static const IClassFactoryVtbl class_factory_vtbl =
{
    class_factory_QueryInterface,
    class_factory_AddRef,
    class_factory_Release,
    class_factory_CreateInstance,
    class_factory_LockServer,
};

static struct class_factory class_factories[] =
{
    {{&class_factory_vtbl}, &CLSID_MsftDiscMaster2, disc_master_create},
    {{&class_factory_vtbl}, &CLSID_MsftDiscRecorder2, disc_recorder_create},
};

HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **out)
{
    unsigned int i;

    TRACE("clsid %s, iid %s, out %p.\n", debugstr_guid(clsid), debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;

    for (i = 0; i < ARRAY_SIZE(class_factories); ++i)
        if (IsEqualGUID(clsid, class_factories[i].clsid))
            return IClassFactory_QueryInterface(&class_factories[i].IClassFactory_iface, iid, out);

    WARN("Class %s is not implemented.\n", debugstr_guid(clsid));
    *out = NULL;
    return CLASS_E_CLASSNOTAVAILABLE;
}

HRESULT WINAPI DllCanUnloadNow(void)
{
    return module_ref ? S_FALSE : S_OK;
}
