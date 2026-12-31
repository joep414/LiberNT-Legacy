/*
 * PROJECT:     LiberNT Image Mastering API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Drive list object of version 2
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 * NOTES:       No drive is ever listed, so nothing can be burned. Results match
 *              Windows 11 on a computer without an optical drive.
 */

#include "imapi2_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(imapi);

/* Enumerator of drives, of which there are none */

struct drive_enum
{
    IEnumVARIANT IEnumVARIANT_iface;
    LONG ref;
};

static struct drive_enum *impl_from_IEnumVARIANT(IEnumVARIANT *iface)
{
    return CONTAINING_RECORD(iface, struct drive_enum, IEnumVARIANT_iface);
}

static HRESULT drive_enum_create(IEnumVARIANT **out);

static HRESULT WINAPI drive_enum_QueryInterface(IEnumVARIANT *iface, REFIID iid, void **out)
{
    if (!out)
        return E_POINTER;

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IEnumVARIANT))
    {
        IEnumVARIANT_AddRef(iface);
        *out = iface;
        return S_OK;
    }

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI drive_enum_AddRef(IEnumVARIANT *iface)
{
    return InterlockedIncrement(&impl_from_IEnumVARIANT(iface)->ref);
}

static ULONG WINAPI drive_enum_Release(IEnumVARIANT *iface)
{
    struct drive_enum *enumerator = impl_from_IEnumVARIANT(iface);
    ULONG ref = InterlockedDecrement(&enumerator->ref);

    if (!ref)
    {
        free(enumerator);
        InterlockedDecrement(&module_ref);
    }
    return ref;
}

static HRESULT WINAPI drive_enum_Next(IEnumVARIANT *iface, ULONG count, VARIANT *drives, ULONG *fetched)
{
    ULONG i;

    if (count && (!drives || (count > 1 && !fetched)))
        return E_POINTER;

    for (i = 0; i < count; ++i)
        VariantInit(&drives[i]);
    if (fetched)
        *fetched = 0;
    return count ? S_FALSE : S_OK;
}

static HRESULT WINAPI drive_enum_Skip(IEnumVARIANT *iface, ULONG count)
{
    return S_FALSE;
}

static HRESULT WINAPI drive_enum_Reset(IEnumVARIANT *iface)
{
    return S_OK;
}

static HRESULT WINAPI drive_enum_Clone(IEnumVARIANT *iface, IEnumVARIANT **out)
{
    if (!out)
        return E_POINTER;
    return drive_enum_create(out);
}

static const IEnumVARIANTVtbl drive_enum_vtbl =
{
    drive_enum_QueryInterface,
    drive_enum_AddRef,
    drive_enum_Release,
    drive_enum_Next,
    drive_enum_Skip,
    drive_enum_Reset,
    drive_enum_Clone,
};

static HRESULT drive_enum_create(IEnumVARIANT **out)
{
    struct drive_enum *enumerator;

    *out = NULL;
    if (!(enumerator = calloc(1, sizeof(*enumerator))))
        return E_OUTOFMEMORY;

    enumerator->IEnumVARIANT_iface.lpVtbl = &drive_enum_vtbl;
    enumerator->ref = 1;
    InterlockedIncrement(&module_ref);
    *out = &enumerator->IEnumVARIANT_iface;
    return S_OK;
}

/* Disc master */

struct event_sink
{
    DDiscMaster2Events *events;
    DWORD cookie;
};

struct disc_master
{
    IDiscMaster2 IDiscMaster2_iface;
    IConnectionPointContainer IConnectionPointContainer_iface;
    IConnectionPoint IConnectionPoint_iface;
    ISupportErrorInfo ISupportErrorInfo_iface;
    IProvideClassInfo IProvideClassInfo_iface;
    LONG ref;

    CRITICAL_SECTION cs;
    struct event_sink *sinks;
    unsigned int sink_count;
    DWORD last_cookie;
};

static struct disc_master *impl_from_IDiscMaster2(IDiscMaster2 *iface)
{
    return CONTAINING_RECORD(iface, struct disc_master, IDiscMaster2_iface);
}

static struct disc_master *impl_from_IConnectionPointContainer(IConnectionPointContainer *iface)
{
    return CONTAINING_RECORD(iface, struct disc_master, IConnectionPointContainer_iface);
}

static struct disc_master *impl_from_IConnectionPoint(IConnectionPoint *iface)
{
    return CONTAINING_RECORD(iface, struct disc_master, IConnectionPoint_iface);
}

static struct disc_master *impl_from_ISupportErrorInfo(ISupportErrorInfo *iface)
{
    return CONTAINING_RECORD(iface, struct disc_master, ISupportErrorInfo_iface);
}

static struct disc_master *impl_from_IProvideClassInfo(IProvideClassInfo *iface)
{
    return CONTAINING_RECORD(iface, struct disc_master, IProvideClassInfo_iface);
}

static HRESULT WINAPI disc_master_QueryInterface(IDiscMaster2 *iface, REFIID iid, void **out)
{
    struct disc_master *master = impl_from_IDiscMaster2(iface);

    TRACE("iface %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDispatch)
            || IsEqualGUID(iid, &IID_IDiscMaster2))
        *out = &master->IDiscMaster2_iface;
    else if (IsEqualGUID(iid, &IID_IConnectionPointContainer))
        *out = &master->IConnectionPointContainer_iface;
    else if (IsEqualGUID(iid, &IID_ISupportErrorInfo))
        *out = &master->ISupportErrorInfo_iface;
    else if (IsEqualGUID(iid, &IID_IProvideClassInfo))
        *out = &master->IProvideClassInfo_iface;
    else
    {
        WARN("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
        *out = NULL;
        return E_NOINTERFACE;
    }

    IDiscMaster2_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI disc_master_AddRef(IDiscMaster2 *iface)
{
    return InterlockedIncrement(&impl_from_IDiscMaster2(iface)->ref);
}

static ULONG WINAPI disc_master_Release(IDiscMaster2 *iface)
{
    struct disc_master *master = impl_from_IDiscMaster2(iface);
    ULONG ref = InterlockedDecrement(&master->ref);
    unsigned int i;

    if (!ref)
    {
        for (i = 0; i < master->sink_count; ++i)
            DDiscMaster2Events_Release(master->sinks[i].events);
        free(master->sinks);
        DeleteCriticalSection(&master->cs);
        free(master);
        InterlockedDecrement(&module_ref);
    }
    return ref;
}

static HRESULT WINAPI disc_master_GetTypeInfoCount(IDiscMaster2 *iface, UINT *count)
{
    if (!count)
        return E_POINTER;
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI disc_master_GetTypeInfo(IDiscMaster2 *iface, UINT index, LCID lcid, ITypeInfo **info)
{
    if (!info)
        return E_POINTER;
    *info = NULL;
    if (index)
        return DISP_E_BADINDEX;
    return get_type_info(&IID_IDiscMaster2, info);
}

static HRESULT WINAPI disc_master_GetIDsOfNames(IDiscMaster2 *iface, REFIID iid,
        LPOLESTR *names, UINT count, LCID lcid, DISPID *ids)
{
    ITypeInfo *info;
    HRESULT hr;

    if (FAILED(hr = get_type_info(&IID_IDiscMaster2, &info)))
        return hr;
    hr = ITypeInfo_GetIDsOfNames(info, names, count, ids);
    ITypeInfo_Release(info);
    return hr;
}

static HRESULT WINAPI disc_master_Invoke(IDiscMaster2 *iface, DISPID id, REFIID iid, LCID lcid,
        WORD flags, DISPPARAMS *params, VARIANT *result, EXCEPINFO *exception, UINT *error)
{
    ITypeInfo *info;
    HRESULT hr;

    if (FAILED(hr = get_type_info(&IID_IDiscMaster2, &info)))
        return hr;
    hr = ITypeInfo_Invoke(info, iface, id, flags, params, result, exception, error);
    ITypeInfo_Release(info);
    return hr;
}

static HRESULT WINAPI disc_master_get__NewEnum(IDiscMaster2 *iface, IEnumVARIANT **out)
{
    TRACE("iface %p, out %p.\n", iface, out);

    if (!out)
        return E_POINTER;
    return drive_enum_create(out);
}

static HRESULT WINAPI disc_master_get_Item(IDiscMaster2 *iface, LONG index, BSTR *value)
{
    TRACE("iface %p, index %ld, value %p.\n", iface, index, value);

    if (!value)
        return E_POINTER;
    *value = NULL;
    return E_INVALIDARG;
}

static HRESULT WINAPI disc_master_get_Count(IDiscMaster2 *iface, LONG *value)
{
    TRACE("iface %p, value %p.\n", iface, value);

    if (!value)
        return E_POINTER;
    *value = 0;
    return S_OK;
}

static HRESULT WINAPI disc_master_get_IsSupportedEnvironment(IDiscMaster2 *iface, VARIANT_BOOL *value)
{
    TRACE("iface %p, value %p.\n", iface, value);

    if (!value)
        return E_POINTER;
    *value = VARIANT_FALSE;
    return S_OK;
}

static const IDiscMaster2Vtbl disc_master_vtbl =
{
    disc_master_QueryInterface,
    disc_master_AddRef,
    disc_master_Release,
    disc_master_GetTypeInfoCount,
    disc_master_GetTypeInfo,
    disc_master_GetIDsOfNames,
    disc_master_Invoke,
    disc_master_get__NewEnum,
    disc_master_get_Item,
    disc_master_get_Count,
    disc_master_get_IsSupportedEnvironment,
};

/* Connection point for the arrival and removal of drives */

static HRESULT WINAPI connection_point_QueryInterface(IConnectionPoint *iface, REFIID iid, void **out)
{
    if (!out)
        return E_POINTER;

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IConnectionPoint))
    {
        IConnectionPoint_AddRef(iface);
        *out = iface;
        return S_OK;
    }

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI connection_point_AddRef(IConnectionPoint *iface)
{
    return IDiscMaster2_AddRef(&impl_from_IConnectionPoint(iface)->IDiscMaster2_iface);
}

static ULONG WINAPI connection_point_Release(IConnectionPoint *iface)
{
    return IDiscMaster2_Release(&impl_from_IConnectionPoint(iface)->IDiscMaster2_iface);
}

static HRESULT WINAPI connection_point_GetConnectionInterface(IConnectionPoint *iface, IID *iid)
{
    if (!iid)
        return E_POINTER;
    *iid = IID_DDiscMaster2Events;
    return S_OK;
}

static HRESULT WINAPI connection_point_GetConnectionPointContainer(IConnectionPoint *iface,
        IConnectionPointContainer **out)
{
    struct disc_master *master = impl_from_IConnectionPoint(iface);

    if (!out)
        return E_POINTER;
    *out = &master->IConnectionPointContainer_iface;
    IConnectionPointContainer_AddRef(*out);
    return S_OK;
}

static HRESULT WINAPI connection_point_Advise(IConnectionPoint *iface, IUnknown *sink, DWORD *cookie)
{
    struct disc_master *master = impl_from_IConnectionPoint(iface);
    struct event_sink *sinks;
    DDiscMaster2Events *events;

    TRACE("iface %p, sink %p, cookie %p.\n", iface, sink, cookie);

    if (cookie)
        *cookie = 0;
    if (!sink || !cookie)
        return E_POINTER;
    if (FAILED(IUnknown_QueryInterface(sink, &IID_DDiscMaster2Events, (void **)&events)))
        return CONNECT_E_CANNOTCONNECT;

    EnterCriticalSection(&master->cs);
    if (!(sinks = realloc(master->sinks, (master->sink_count + 1) * sizeof(*sinks))))
    {
        LeaveCriticalSection(&master->cs);
        DDiscMaster2Events_Release(events);
        return E_OUTOFMEMORY;
    }
    master->sinks = sinks;
    sinks[master->sink_count].events = events;
    sinks[master->sink_count++].cookie = *cookie = ++master->last_cookie;
    LeaveCriticalSection(&master->cs);
    return S_OK;
}

static HRESULT WINAPI connection_point_Unadvise(IConnectionPoint *iface, DWORD cookie)
{
    struct disc_master *master = impl_from_IConnectionPoint(iface);
    DDiscMaster2Events *events = NULL;
    unsigned int i;

    TRACE("iface %p, cookie %lu.\n", iface, cookie);

    EnterCriticalSection(&master->cs);
    for (i = 0; i < master->sink_count; ++i)
    {
        if (master->sinks[i].cookie == cookie)
        {
            events = master->sinks[i].events;
            master->sinks[i] = master->sinks[--master->sink_count];
            break;
        }
    }
    LeaveCriticalSection(&master->cs);

    if (!events)
        return CONNECT_E_NOCONNECTION;
    DDiscMaster2Events_Release(events);
    return S_OK;
}

static HRESULT WINAPI connection_point_EnumConnections(IConnectionPoint *iface, IEnumConnections **out)
{
    FIXME("iface %p, out %p stub!\n", iface, out);

    if (!out)
        return E_POINTER;
    *out = NULL;
    return E_NOTIMPL;
}

static const IConnectionPointVtbl connection_point_vtbl =
{
    connection_point_QueryInterface,
    connection_point_AddRef,
    connection_point_Release,
    connection_point_GetConnectionInterface,
    connection_point_GetConnectionPointContainer,
    connection_point_Advise,
    connection_point_Unadvise,
    connection_point_EnumConnections,
};

/* Enumerator of the single connection point */

struct point_enum
{
    IEnumConnectionPoints IEnumConnectionPoints_iface;
    LONG ref;
    IConnectionPoint *point;
    BOOL done;
};

static struct point_enum *impl_from_IEnumConnectionPoints(IEnumConnectionPoints *iface)
{
    return CONTAINING_RECORD(iface, struct point_enum, IEnumConnectionPoints_iface);
}

static HRESULT point_enum_create(IConnectionPoint *point, BOOL done, IEnumConnectionPoints **out);

static HRESULT WINAPI point_enum_QueryInterface(IEnumConnectionPoints *iface, REFIID iid, void **out)
{
    if (!out)
        return E_POINTER;

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IEnumConnectionPoints))
    {
        IEnumConnectionPoints_AddRef(iface);
        *out = iface;
        return S_OK;
    }

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI point_enum_AddRef(IEnumConnectionPoints *iface)
{
    return InterlockedIncrement(&impl_from_IEnumConnectionPoints(iface)->ref);
}

static ULONG WINAPI point_enum_Release(IEnumConnectionPoints *iface)
{
    struct point_enum *enumerator = impl_from_IEnumConnectionPoints(iface);
    ULONG ref = InterlockedDecrement(&enumerator->ref);

    if (!ref)
    {
        IConnectionPoint_Release(enumerator->point);
        free(enumerator);
    }
    return ref;
}

static HRESULT WINAPI point_enum_Next(IEnumConnectionPoints *iface, ULONG count,
        IConnectionPoint **points, ULONG *fetched)
{
    struct point_enum *enumerator = impl_from_IEnumConnectionPoints(iface);
    ULONG got = 0;

    if (count && (!points || (count > 1 && !fetched)))
        return E_POINTER;

    if (count && !enumerator->done)
    {
        points[0] = enumerator->point;
        IConnectionPoint_AddRef(points[0]);
        enumerator->done = TRUE;
        got = 1;
    }
    if (fetched)
        *fetched = got;
    return got == count ? S_OK : S_FALSE;
}

static HRESULT WINAPI point_enum_Skip(IEnumConnectionPoints *iface, ULONG count)
{
    struct point_enum *enumerator = impl_from_IEnumConnectionPoints(iface);
    ULONG left = enumerator->done ? 0 : 1;

    if (count)
        enumerator->done = TRUE;
    return count <= left ? S_OK : S_FALSE;
}

static HRESULT WINAPI point_enum_Reset(IEnumConnectionPoints *iface)
{
    impl_from_IEnumConnectionPoints(iface)->done = FALSE;
    return S_OK;
}

static HRESULT WINAPI point_enum_Clone(IEnumConnectionPoints *iface, IEnumConnectionPoints **out)
{
    struct point_enum *enumerator = impl_from_IEnumConnectionPoints(iface);

    if (!out)
        return E_POINTER;
    return point_enum_create(enumerator->point, enumerator->done, out);
}

static const IEnumConnectionPointsVtbl point_enum_vtbl =
{
    point_enum_QueryInterface,
    point_enum_AddRef,
    point_enum_Release,
    point_enum_Next,
    point_enum_Skip,
    point_enum_Reset,
    point_enum_Clone,
};

static HRESULT point_enum_create(IConnectionPoint *point, BOOL done, IEnumConnectionPoints **out)
{
    struct point_enum *enumerator;

    *out = NULL;
    if (!(enumerator = calloc(1, sizeof(*enumerator))))
        return E_OUTOFMEMORY;

    enumerator->IEnumConnectionPoints_iface.lpVtbl = &point_enum_vtbl;
    enumerator->ref = 1;
    enumerator->point = point;
    enumerator->done = done;
    IConnectionPoint_AddRef(point);
    *out = &enumerator->IEnumConnectionPoints_iface;
    return S_OK;
}

static HRESULT WINAPI container_QueryInterface(IConnectionPointContainer *iface, REFIID iid, void **out)
{
    return IDiscMaster2_QueryInterface(&impl_from_IConnectionPointContainer(iface)->IDiscMaster2_iface, iid, out);
}

static ULONG WINAPI container_AddRef(IConnectionPointContainer *iface)
{
    return IDiscMaster2_AddRef(&impl_from_IConnectionPointContainer(iface)->IDiscMaster2_iface);
}

static ULONG WINAPI container_Release(IConnectionPointContainer *iface)
{
    return IDiscMaster2_Release(&impl_from_IConnectionPointContainer(iface)->IDiscMaster2_iface);
}

static HRESULT WINAPI container_EnumConnectionPoints(IConnectionPointContainer *iface, IEnumConnectionPoints **out)
{
    if (!out)
        return E_POINTER;
    return point_enum_create(&impl_from_IConnectionPointContainer(iface)->IConnectionPoint_iface, FALSE, out);
}

static HRESULT WINAPI container_FindConnectionPoint(IConnectionPointContainer *iface, REFIID iid,
        IConnectionPoint **out)
{
    TRACE("iface %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;
    *out = NULL;
    if (!IsEqualGUID(iid, &IID_DDiscMaster2Events))
        return CONNECT_E_NOCONNECTION;

    *out = &impl_from_IConnectionPointContainer(iface)->IConnectionPoint_iface;
    IConnectionPoint_AddRef(*out);
    return S_OK;
}

static const IConnectionPointContainerVtbl container_vtbl =
{
    container_QueryInterface,
    container_AddRef,
    container_Release,
    container_EnumConnectionPoints,
    container_FindConnectionPoint,
};

static HRESULT WINAPI error_info_QueryInterface(ISupportErrorInfo *iface, REFIID iid, void **out)
{
    return IDiscMaster2_QueryInterface(&impl_from_ISupportErrorInfo(iface)->IDiscMaster2_iface, iid, out);
}

static ULONG WINAPI error_info_AddRef(ISupportErrorInfo *iface)
{
    return IDiscMaster2_AddRef(&impl_from_ISupportErrorInfo(iface)->IDiscMaster2_iface);
}

static ULONG WINAPI error_info_Release(ISupportErrorInfo *iface)
{
    return IDiscMaster2_Release(&impl_from_ISupportErrorInfo(iface)->IDiscMaster2_iface);
}

static HRESULT WINAPI error_info_InterfaceSupportsErrorInfo(ISupportErrorInfo *iface, REFIID iid)
{
    return IsEqualGUID(iid, &IID_IDiscMaster2) ? S_OK : S_FALSE;
}

static const ISupportErrorInfoVtbl error_info_vtbl =
{
    error_info_QueryInterface,
    error_info_AddRef,
    error_info_Release,
    error_info_InterfaceSupportsErrorInfo,
};

static HRESULT WINAPI class_info_QueryInterface(IProvideClassInfo *iface, REFIID iid, void **out)
{
    return IDiscMaster2_QueryInterface(&impl_from_IProvideClassInfo(iface)->IDiscMaster2_iface, iid, out);
}

static ULONG WINAPI class_info_AddRef(IProvideClassInfo *iface)
{
    return IDiscMaster2_AddRef(&impl_from_IProvideClassInfo(iface)->IDiscMaster2_iface);
}

static ULONG WINAPI class_info_Release(IProvideClassInfo *iface)
{
    return IDiscMaster2_Release(&impl_from_IProvideClassInfo(iface)->IDiscMaster2_iface);
}

static HRESULT WINAPI class_info_GetClassInfo(IProvideClassInfo *iface, ITypeInfo **info)
{
    if (!info)
        return E_POINTER;
    return get_type_info(&CLSID_MsftDiscMaster2, info);
}

static const IProvideClassInfoVtbl class_info_vtbl =
{
    class_info_QueryInterface,
    class_info_AddRef,
    class_info_Release,
    class_info_GetClassInfo,
};

HRESULT disc_master_create(REFIID iid, void **out)
{
    struct disc_master *master;
    HRESULT hr;

    if (!(master = calloc(1, sizeof(*master))))
        return E_OUTOFMEMORY;

    master->IDiscMaster2_iface.lpVtbl = &disc_master_vtbl;
    master->IConnectionPointContainer_iface.lpVtbl = &container_vtbl;
    master->IConnectionPoint_iface.lpVtbl = &connection_point_vtbl;
    master->ISupportErrorInfo_iface.lpVtbl = &error_info_vtbl;
    master->IProvideClassInfo_iface.lpVtbl = &class_info_vtbl;
    master->ref = 1;
    InitializeCriticalSection(&master->cs);
    InterlockedIncrement(&module_ref);

    hr = IDiscMaster2_QueryInterface(&master->IDiscMaster2_iface, iid, out);
    IDiscMaster2_Release(&master->IDiscMaster2_iface);
    return hr;
}
