/*
 * PROJECT:     LiberNT Image Mastering API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Drive object of version 2
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 * NOTES:       The disc master lists no drives, so there is no identifier that
 *              this object can be initialized with, and it never leaves the
 *              uninitialized state.
 */

#include "imapi2_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(imapi);

#define E_NULL_REFERENCE HRESULT_FROM_WIN32(RPC_X_NULL_REF_POINTER)

struct disc_recorder
{
    IDiscRecorder2 IDiscRecorder2_iface;
    ISupportErrorInfo ISupportErrorInfo_iface;
    IUnknown *marshaler;
    LONG ref;
};

static struct disc_recorder *impl_from_IDiscRecorder2(IDiscRecorder2 *iface)
{
    return CONTAINING_RECORD(iface, struct disc_recorder, IDiscRecorder2_iface);
}

static struct disc_recorder *impl_from_ISupportErrorInfo(ISupportErrorInfo *iface)
{
    return CONTAINING_RECORD(iface, struct disc_recorder, ISupportErrorInfo_iface);
}

static HRESULT WINAPI disc_recorder_QueryInterface(IDiscRecorder2 *iface, REFIID iid, void **out)
{
    struct disc_recorder *recorder = impl_from_IDiscRecorder2(iface);

    TRACE("iface %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDispatch)
            || IsEqualGUID(iid, &IID_IDiscRecorder2))
        *out = &recorder->IDiscRecorder2_iface;
    else if (IsEqualGUID(iid, &IID_ISupportErrorInfo))
        *out = &recorder->ISupportErrorInfo_iface;
    else if (IsEqualGUID(iid, &IID_IMarshal))
        return IUnknown_QueryInterface(recorder->marshaler, iid, out);
    else
    {
        WARN("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
        *out = NULL;
        return E_NOINTERFACE;
    }

    IDiscRecorder2_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI disc_recorder_AddRef(IDiscRecorder2 *iface)
{
    return InterlockedIncrement(&impl_from_IDiscRecorder2(iface)->ref);
}

static ULONG WINAPI disc_recorder_Release(IDiscRecorder2 *iface)
{
    struct disc_recorder *recorder = impl_from_IDiscRecorder2(iface);
    ULONG ref = InterlockedDecrement(&recorder->ref);

    if (!ref)
    {
        /* The marshaler may use its outer object while it goes away */
        recorder->ref = 1;
        IUnknown_Release(recorder->marshaler);
        free(recorder);
        InterlockedDecrement(&module_ref);
    }
    return ref;
}

static HRESULT WINAPI disc_recorder_GetTypeInfoCount(IDiscRecorder2 *iface, UINT *count)
{
    if (!count)
        return E_POINTER;
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI disc_recorder_GetTypeInfo(IDiscRecorder2 *iface, UINT index, LCID lcid, ITypeInfo **info)
{
    if (!info)
        return E_POINTER;
    *info = NULL;
    if (index)
        return DISP_E_BADINDEX;
    return get_type_info(&IID_IDiscRecorder2, info);
}

static HRESULT WINAPI disc_recorder_GetIDsOfNames(IDiscRecorder2 *iface, REFIID iid,
        LPOLESTR *names, UINT count, LCID lcid, DISPID *ids)
{
    ITypeInfo *info;
    HRESULT hr;

    if (FAILED(hr = get_type_info(&IID_IDiscRecorder2, &info)))
        return hr;
    hr = ITypeInfo_GetIDsOfNames(info, names, count, ids);
    ITypeInfo_Release(info);
    return hr;
}

static HRESULT WINAPI disc_recorder_Invoke(IDiscRecorder2 *iface, DISPID id, REFIID iid, LCID lcid,
        WORD flags, DISPPARAMS *params, VARIANT *result, EXCEPINFO *exception, UINT *error)
{
    ITypeInfo *info;
    HRESULT hr;

    if (FAILED(hr = get_type_info(&IID_IDiscRecorder2, &info)))
        return hr;
    hr = ITypeInfo_Invoke(info, iface, id, flags, params, result, exception, error);
    ITypeInfo_Release(info);
    return hr;
}

static HRESULT WINAPI disc_recorder_EjectMedia(IDiscRecorder2 *iface)
{
    return E_FAIL;
}

static HRESULT WINAPI disc_recorder_CloseTray(IDiscRecorder2 *iface)
{
    return E_FAIL;
}

static HRESULT WINAPI disc_recorder_AcquireExclusiveAccess(IDiscRecorder2 *iface, VARIANT_BOOL force, BSTR client)
{
    return E_FAIL;
}

static HRESULT WINAPI disc_recorder_ReleaseExclusiveAccess(IDiscRecorder2 *iface)
{
    return E_FAIL;
}

static HRESULT WINAPI disc_recorder_DisableMcn(IDiscRecorder2 *iface)
{
    return E_FAIL;
}

static HRESULT WINAPI disc_recorder_EnableMcn(IDiscRecorder2 *iface)
{
    return E_FAIL;
}

static HRESULT WINAPI disc_recorder_InitializeDiscRecorder(IDiscRecorder2 *iface, BSTR id)
{
    TRACE("iface %p, id %s.\n", iface, debugstr_w(id));

    if (!SysStringLen(id))
        return E_INVALIDARG;
    return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
}

static HRESULT no_string(BSTR *value)
{
    if (!value)
        return E_NULL_REFERENCE;
    *value = NULL;
    return E_FAIL;
}

static HRESULT no_array(SAFEARRAY **value)
{
    if (!value)
        return E_NULL_REFERENCE;
    *value = NULL;
    return E_FAIL;
}

static HRESULT WINAPI disc_recorder_get_ActiveDiscRecorder(IDiscRecorder2 *iface, BSTR *value)
{
    return no_string(value);
}

static HRESULT WINAPI disc_recorder_get_VendorId(IDiscRecorder2 *iface, BSTR *value)
{
    return no_string(value);
}

static HRESULT WINAPI disc_recorder_get_ProductId(IDiscRecorder2 *iface, BSTR *value)
{
    return no_string(value);
}

static HRESULT WINAPI disc_recorder_get_ProductRevision(IDiscRecorder2 *iface, BSTR *value)
{
    return no_string(value);
}

static HRESULT WINAPI disc_recorder_get_VolumeName(IDiscRecorder2 *iface, BSTR *value)
{
    return no_string(value);
}

static HRESULT WINAPI disc_recorder_get_VolumePathNames(IDiscRecorder2 *iface, SAFEARRAY **value)
{
    return no_array(value);
}

static HRESULT WINAPI disc_recorder_get_DeviceCanLoadMedia(IDiscRecorder2 *iface, VARIANT_BOOL *value)
{
    if (!value)
        return E_NULL_REFERENCE;
    *value = VARIANT_FALSE;
    return E_FAIL;
}

static HRESULT WINAPI disc_recorder_get_LegacyDeviceNumber(IDiscRecorder2 *iface, LONG *value)
{
    if (!value)
        return E_NULL_REFERENCE;
    *value = -1;
    return E_FAIL;
}

static HRESULT WINAPI disc_recorder_get_SupportedFeaturePages(IDiscRecorder2 *iface, SAFEARRAY **value)
{
    return no_array(value);
}

static HRESULT WINAPI disc_recorder_get_CurrentFeaturePages(IDiscRecorder2 *iface, SAFEARRAY **value)
{
    return no_array(value);
}

static HRESULT WINAPI disc_recorder_get_SupportedProfiles(IDiscRecorder2 *iface, SAFEARRAY **value)
{
    return no_array(value);
}

static HRESULT WINAPI disc_recorder_get_CurrentProfiles(IDiscRecorder2 *iface, SAFEARRAY **value)
{
    return no_array(value);
}

static HRESULT WINAPI disc_recorder_get_SupportedModePages(IDiscRecorder2 *iface, SAFEARRAY **value)
{
    return no_array(value);
}

static HRESULT WINAPI disc_recorder_get_ExclusiveAccessOwner(IDiscRecorder2 *iface, BSTR *value)
{
    return no_string(value);
}

static const IDiscRecorder2Vtbl disc_recorder_vtbl =
{
    disc_recorder_QueryInterface,
    disc_recorder_AddRef,
    disc_recorder_Release,
    disc_recorder_GetTypeInfoCount,
    disc_recorder_GetTypeInfo,
    disc_recorder_GetIDsOfNames,
    disc_recorder_Invoke,
    disc_recorder_EjectMedia,
    disc_recorder_CloseTray,
    disc_recorder_AcquireExclusiveAccess,
    disc_recorder_ReleaseExclusiveAccess,
    disc_recorder_DisableMcn,
    disc_recorder_EnableMcn,
    disc_recorder_InitializeDiscRecorder,
    disc_recorder_get_ActiveDiscRecorder,
    disc_recorder_get_VendorId,
    disc_recorder_get_ProductId,
    disc_recorder_get_ProductRevision,
    disc_recorder_get_VolumeName,
    disc_recorder_get_VolumePathNames,
    disc_recorder_get_DeviceCanLoadMedia,
    disc_recorder_get_LegacyDeviceNumber,
    disc_recorder_get_SupportedFeaturePages,
    disc_recorder_get_CurrentFeaturePages,
    disc_recorder_get_SupportedProfiles,
    disc_recorder_get_CurrentProfiles,
    disc_recorder_get_SupportedModePages,
    disc_recorder_get_ExclusiveAccessOwner,
};

static HRESULT WINAPI error_info_QueryInterface(ISupportErrorInfo *iface, REFIID iid, void **out)
{
    return IDiscRecorder2_QueryInterface(&impl_from_ISupportErrorInfo(iface)->IDiscRecorder2_iface, iid, out);
}

static ULONG WINAPI error_info_AddRef(ISupportErrorInfo *iface)
{
    return IDiscRecorder2_AddRef(&impl_from_ISupportErrorInfo(iface)->IDiscRecorder2_iface);
}

static ULONG WINAPI error_info_Release(ISupportErrorInfo *iface)
{
    return IDiscRecorder2_Release(&impl_from_ISupportErrorInfo(iface)->IDiscRecorder2_iface);
}

static HRESULT WINAPI error_info_InterfaceSupportsErrorInfo(ISupportErrorInfo *iface, REFIID iid)
{
    return IsEqualGUID(iid, &IID_IDiscRecorder2) ? S_OK : S_FALSE;
}

static const ISupportErrorInfoVtbl error_info_vtbl =
{
    error_info_QueryInterface,
    error_info_AddRef,
    error_info_Release,
    error_info_InterfaceSupportsErrorInfo,
};

HRESULT disc_recorder_create(REFIID iid, void **out)
{
    struct disc_recorder *recorder;
    HRESULT hr;

    if (!(recorder = calloc(1, sizeof(*recorder))))
        return E_OUTOFMEMORY;

    recorder->IDiscRecorder2_iface.lpVtbl = &disc_recorder_vtbl;
    recorder->ISupportErrorInfo_iface.lpVtbl = &error_info_vtbl;
    recorder->ref = 1;
    if (FAILED(hr = CoCreateFreeThreadedMarshaler((IUnknown *)&recorder->IDiscRecorder2_iface, &recorder->marshaler)))
    {
        free(recorder);
        return hr;
    }
    InterlockedIncrement(&module_ref);

    hr = IDiscRecorder2_QueryInterface(&recorder->IDiscRecorder2_iface, iid, out);
    IDiscRecorder2_Release(&recorder->IDiscRecorder2_iface);
    return hr;
}
