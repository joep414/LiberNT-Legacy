/*
 * PROJECT:     LiberNT Image Mastering API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Disc master object of the Image Mastering API version 1
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 * NOTES:       No recorder is ever reported, so nothing can be staged or burned.
 *              Results match Windows 11 on a computer without a recorder.
 */

#define COBJMACROS
#include <stdarg.h>
#include <stdlib.h>

#include <windef.h>
#include <winbase.h>
#include <winerror.h>
#include <objbase.h>
#include <initguid.h>
#include <imapi.h>
#include <imapierror.h>
#include <wine/debug.h>

WINE_DEFAULT_DEBUG_CHANNEL(imapi);

/* A 74 minute disc */
#define DISC_BLOCKS             333000
/* What the empty Joliet file system takes */
#define JOLIET_EMPTY_BLOCKS     301
#define AUDIO_BLOCK_SIZE        2352
#define DATA_BLOCK_SIZE         2048

#define E_NULL_REFERENCE        HRESULT_FROM_WIN32(RPC_X_NULL_REF_POINTER)

static LONG module_ref;

/* Enumerator of formats, or of recorders, of which there are none */

struct format_enum
{
    IEnumDiscMasterFormats IEnumDiscMasterFormats_iface;
    LONG ref;
    ULONG index;
};

static const IID *const formats[] = {&IID_IRedbookDiscMaster, &IID_IJolietDiscMaster};

static struct format_enum *impl_from_IEnumDiscMasterFormats(IEnumDiscMasterFormats *iface)
{
    return CONTAINING_RECORD(iface, struct format_enum, IEnumDiscMasterFormats_iface);
}

static HRESULT format_enum_create(ULONG index, IEnumDiscMasterFormats **out);

static HRESULT WINAPI format_enum_QueryInterface(IEnumDiscMasterFormats *iface, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IEnumDiscMasterFormats))
    {
        IEnumDiscMasterFormats_AddRef(iface);
        *out = iface;
        return S_OK;
    }

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI format_enum_AddRef(IEnumDiscMasterFormats *iface)
{
    return InterlockedIncrement(&impl_from_IEnumDiscMasterFormats(iface)->ref);
}

static ULONG WINAPI format_enum_Release(IEnumDiscMasterFormats *iface)
{
    struct format_enum *enumerator = impl_from_IEnumDiscMasterFormats(iface);
    ULONG ref = InterlockedDecrement(&enumerator->ref);

    if (!ref)
    {
        free(enumerator);
        InterlockedDecrement(&module_ref);
    }
    return ref;
}

static HRESULT WINAPI format_enum_Next(IEnumDiscMasterFormats *iface, ULONG count, IID *ids, ULONG *fetched)
{
    struct format_enum *enumerator = impl_from_IEnumDiscMasterFormats(iface);
    ULONG i;

    if (count && !ids)
        return E_POINTER;

    for (i = 0; i < count && enumerator->index < ARRAY_SIZE(formats); ++i)
        ids[i] = *formats[enumerator->index++];

    if (fetched)
        *fetched = i;
    return i == count ? S_OK : S_FALSE;
}

static HRESULT WINAPI format_enum_Skip(IEnumDiscMasterFormats *iface, ULONG count)
{
    struct format_enum *enumerator = impl_from_IEnumDiscMasterFormats(iface);
    ULONG left = ARRAY_SIZE(formats) - enumerator->index;

    enumerator->index += min(count, left);
    return count <= left ? S_OK : S_FALSE;
}

static HRESULT WINAPI format_enum_Reset(IEnumDiscMasterFormats *iface)
{
    impl_from_IEnumDiscMasterFormats(iface)->index = 0;
    return S_OK;
}

static HRESULT WINAPI format_enum_Clone(IEnumDiscMasterFormats *iface, IEnumDiscMasterFormats **out)
{
    if (!out)
        return E_POINTER;
    return format_enum_create(impl_from_IEnumDiscMasterFormats(iface)->index, out);
}

static const IEnumDiscMasterFormatsVtbl format_enum_vtbl =
{
    format_enum_QueryInterface,
    format_enum_AddRef,
    format_enum_Release,
    format_enum_Next,
    format_enum_Skip,
    format_enum_Reset,
    format_enum_Clone,
};

static HRESULT format_enum_create(ULONG index, IEnumDiscMasterFormats **out)
{
    struct format_enum *enumerator;

    if (!(enumerator = calloc(1, sizeof(*enumerator))))
        return E_OUTOFMEMORY;

    enumerator->IEnumDiscMasterFormats_iface.lpVtbl = &format_enum_vtbl;
    enumerator->ref = 1;
    enumerator->index = index;
    InterlockedIncrement(&module_ref);
    *out = &enumerator->IEnumDiscMasterFormats_iface;
    return S_OK;
}

struct recorder_enum
{
    IEnumDiscRecorders IEnumDiscRecorders_iface;
    LONG ref;
};

static struct recorder_enum *impl_from_IEnumDiscRecorders(IEnumDiscRecorders *iface)
{
    return CONTAINING_RECORD(iface, struct recorder_enum, IEnumDiscRecorders_iface);
}

static HRESULT recorder_enum_create(IEnumDiscRecorders **out);

static HRESULT WINAPI recorder_enum_QueryInterface(IEnumDiscRecorders *iface, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IEnumDiscRecorders))
    {
        IEnumDiscRecorders_AddRef(iface);
        *out = iface;
        return S_OK;
    }

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI recorder_enum_AddRef(IEnumDiscRecorders *iface)
{
    return InterlockedIncrement(&impl_from_IEnumDiscRecorders(iface)->ref);
}

static ULONG WINAPI recorder_enum_Release(IEnumDiscRecorders *iface)
{
    struct recorder_enum *enumerator = impl_from_IEnumDiscRecorders(iface);
    ULONG ref = InterlockedDecrement(&enumerator->ref);

    if (!ref)
    {
        free(enumerator);
        InterlockedDecrement(&module_ref);
    }
    return ref;
}

static HRESULT WINAPI recorder_enum_Next(IEnumDiscRecorders *iface, ULONG count,
        IDiscRecorder **recorders, ULONG *fetched)
{
    if (count && !recorders)
        return E_POINTER;

    if (count)
        memset(recorders, 0, count * sizeof(*recorders));
    if (fetched)
        *fetched = 0;
    return count ? S_FALSE : S_OK;
}

static HRESULT WINAPI recorder_enum_Skip(IEnumDiscRecorders *iface, ULONG count)
{
    return S_OK;
}

static HRESULT WINAPI recorder_enum_Reset(IEnumDiscRecorders *iface)
{
    return S_OK;
}

static HRESULT WINAPI recorder_enum_Clone(IEnumDiscRecorders *iface, IEnumDiscRecorders **out)
{
    if (!out)
        return E_POINTER;
    return recorder_enum_create(out);
}

static const IEnumDiscRecordersVtbl recorder_enum_vtbl =
{
    recorder_enum_QueryInterface,
    recorder_enum_AddRef,
    recorder_enum_Release,
    recorder_enum_Next,
    recorder_enum_Skip,
    recorder_enum_Reset,
    recorder_enum_Clone,
};

static HRESULT recorder_enum_create(IEnumDiscRecorders **out)
{
    struct recorder_enum *enumerator;

    if (!(enumerator = calloc(1, sizeof(*enumerator))))
        return E_OUTOFMEMORY;

    enumerator->IEnumDiscRecorders_iface.lpVtbl = &recorder_enum_vtbl;
    enumerator->ref = 1;
    InterlockedIncrement(&module_ref);
    *out = &enumerator->IEnumDiscRecorders_iface;
    return S_OK;
}

/* Disc master */

#define MAX_PROGRESS_SINKS 16

struct disc_master
{
    IDiscMaster IDiscMaster_iface;
    IRedbookDiscMaster IRedbookDiscMaster_iface;
    IJolietDiscMaster IJolietDiscMaster_iface;
    LONG ref;

    CRITICAL_SECTION cs;
    BOOL open;
    const IID *format;
    IDiscMasterProgressEvents *sinks[MAX_PROGRESS_SINKS];
};

static struct disc_master *impl_from_IDiscMaster(IDiscMaster *iface)
{
    return CONTAINING_RECORD(iface, struct disc_master, IDiscMaster_iface);
}

static struct disc_master *impl_from_IRedbookDiscMaster(IRedbookDiscMaster *iface)
{
    return CONTAINING_RECORD(iface, struct disc_master, IRedbookDiscMaster_iface);
}

static struct disc_master *impl_from_IJolietDiscMaster(IJolietDiscMaster *iface)
{
    return CONTAINING_RECORD(iface, struct disc_master, IJolietDiscMaster_iface);
}

/* Whether the object is open and, if a format is given, has it selected */
static HRESULT disc_master_check(struct disc_master *master, const IID *format)
{
    HRESULT hr = S_OK;

    EnterCriticalSection(&master->cs);
    if (!master->open)
        hr = IMAPI_E_NOTOPENED;
    else if (format && master->format != format)
        hr = IMAPI_E_WRONGFORMAT;
    LeaveCriticalSection(&master->cs);
    return hr;
}

static void disc_master_release_sinks(struct disc_master *master)
{
    IDiscMasterProgressEvents *sinks[MAX_PROGRESS_SINKS];
    unsigned int i;

    EnterCriticalSection(&master->cs);
    memcpy(sinks, master->sinks, sizeof(sinks));
    memset(master->sinks, 0, sizeof(master->sinks));
    LeaveCriticalSection(&master->cs);

    for (i = 0; i < ARRAY_SIZE(sinks); ++i)
        if (sinks[i])
            IDiscMasterProgressEvents_Release(sinks[i]);
}

static HRESULT WINAPI disc_master_QueryInterface(IDiscMaster *iface, REFIID iid, void **out)
{
    struct disc_master *master = impl_from_IDiscMaster(iface);

    TRACE("iface %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDiscMaster))
        *out = &master->IDiscMaster_iface;
    else if (IsEqualGUID(iid, &IID_IRedbookDiscMaster))
        *out = &master->IRedbookDiscMaster_iface;
    else if (IsEqualGUID(iid, &IID_IJolietDiscMaster))
        *out = &master->IJolietDiscMaster_iface;
    else
    {
        *out = NULL;
        WARN("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
        return E_NOINTERFACE;
    }

    IDiscMaster_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI disc_master_AddRef(IDiscMaster *iface)
{
    return InterlockedIncrement(&impl_from_IDiscMaster(iface)->ref);
}

static ULONG WINAPI disc_master_Release(IDiscMaster *iface)
{
    struct disc_master *master = impl_from_IDiscMaster(iface);
    ULONG ref = InterlockedDecrement(&master->ref);

    if (!ref)
    {
        disc_master_release_sinks(master);
        DeleteCriticalSection(&master->cs);
        free(master);
        InterlockedDecrement(&module_ref);
    }
    return ref;
}

static HRESULT WINAPI disc_master_Open(IDiscMaster *iface)
{
    struct disc_master *master = impl_from_IDiscMaster(iface);
    HRESULT hr = S_OK;

    TRACE("iface %p.\n", iface);

    EnterCriticalSection(&master->cs);
    if (master->open)
        hr = IMAPI_E_ALREADYOPEN;
    else
    {
        master->open = TRUE;
        master->format = &IID_IJolietDiscMaster;
    }
    LeaveCriticalSection(&master->cs);
    return hr;
}

static HRESULT WINAPI disc_master_EnumDiscMasterFormats(IDiscMaster *iface, IEnumDiscMasterFormats **out)
{
    HRESULT hr;

    TRACE("iface %p, out %p.\n", iface, out);

    if (!out)
        return E_NULL_REFERENCE;
    *out = NULL;
    if (FAILED(hr = disc_master_check(impl_from_IDiscMaster(iface), NULL)))
        return hr;
    return format_enum_create(0, out);
}

static HRESULT WINAPI disc_master_GetActiveDiscMasterFormat(IDiscMaster *iface, IID *format)
{
    struct disc_master *master = impl_from_IDiscMaster(iface);
    HRESULT hr = S_OK;

    TRACE("iface %p, format %p.\n", iface, format);

    if (!format)
        return E_NULL_REFERENCE;

    EnterCriticalSection(&master->cs);
    if (master->open)
        *format = *master->format;
    else
        hr = IMAPI_E_NOTOPENED;
    LeaveCriticalSection(&master->cs);
    return hr;
}

static HRESULT WINAPI disc_master_SetActiveDiscMasterFormat(IDiscMaster *iface, REFIID iid, void **out)
{
    struct disc_master *master = impl_from_IDiscMaster(iface);
    unsigned int i;
    HRESULT hr;

    TRACE("iface %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (!iid || !out)
        return E_NULL_REFERENCE;
    *out = NULL;
    if (FAILED(hr = disc_master_check(master, NULL)))
        return hr;
    if (FAILED(hr = IDiscMaster_QueryInterface(iface, iid, out)))
        return hr;

    EnterCriticalSection(&master->cs);
    for (i = 0; i < ARRAY_SIZE(formats); ++i)
        if (IsEqualGUID(iid, formats[i]))
            master->format = formats[i];
    LeaveCriticalSection(&master->cs);
    return S_OK;
}

static HRESULT WINAPI disc_master_EnumDiscRecorders(IDiscMaster *iface, IEnumDiscRecorders **out)
{
    HRESULT hr;

    TRACE("iface %p, out %p.\n", iface, out);

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (FAILED(hr = disc_master_check(impl_from_IDiscMaster(iface), NULL)))
        return hr;
    return recorder_enum_create(out);
}

static HRESULT WINAPI disc_master_GetActiveDiscRecorder(IDiscMaster *iface, IDiscRecorder **recorder)
{
    HRESULT hr;

    TRACE("iface %p, recorder %p.\n", iface, recorder);

    if (!recorder)
        return E_NULL_REFERENCE;
    *recorder = NULL;
    if (FAILED(hr = disc_master_check(impl_from_IDiscMaster(iface), NULL)))
        return hr;
    return IMAPI_E_NOACTIVERECORDER;
}

static HRESULT WINAPI disc_master_SetActiveDiscRecorder(IDiscMaster *iface, IDiscRecorder *recorder)
{
    HRESULT hr;

    TRACE("iface %p, recorder %p.\n", iface, recorder);

    if (!recorder)
        return E_NULL_REFERENCE;
    if (FAILED(hr = disc_master_check(impl_from_IDiscMaster(iface), NULL)))
        return hr;
    /* Only recorders from EnumDiscRecorders() can be used. */
    return IMAPI_E_DEVICE_NOTPRESENT;
}

static HRESULT WINAPI disc_master_ClearFormatContent(IDiscMaster *iface)
{
    TRACE("iface %p.\n", iface);

    return disc_master_check(impl_from_IDiscMaster(iface), NULL);
}

static HRESULT WINAPI disc_master_ProgressAdvise(IDiscMaster *iface,
        IDiscMasterProgressEvents *events, UINT_PTR *cookie)
{
    struct disc_master *master = impl_from_IDiscMaster(iface);
    HRESULT hr;
    unsigned int i;

    TRACE("iface %p, events %p, cookie %p.\n", iface, events, cookie);

    if (FAILED(hr = disc_master_check(master, NULL)))
        return hr;
    if (!events || !cookie)
        return E_POINTER;

    hr = E_OUTOFMEMORY;
    EnterCriticalSection(&master->cs);
    for (i = 0; i < ARRAY_SIZE(master->sinks); ++i)
    {
        if (master->sinks[i])
            continue;
        IDiscMasterProgressEvents_AddRef(events);
        master->sinks[i] = events;
        *cookie = i + 1;
        hr = S_OK;
        break;
    }
    LeaveCriticalSection(&master->cs);
    return hr;
}

static HRESULT WINAPI disc_master_ProgressUnadvise(IDiscMaster *iface, UINT_PTR cookie)
{
    struct disc_master *master = impl_from_IDiscMaster(iface);
    IDiscMasterProgressEvents *events = NULL;
    HRESULT hr;

    TRACE("iface %p, cookie %#Ix.\n", iface, cookie);

    if (FAILED(hr = disc_master_check(master, NULL)))
        return hr;

    EnterCriticalSection(&master->cs);
    if (cookie && cookie <= ARRAY_SIZE(master->sinks))
    {
        events = master->sinks[cookie - 1];
        master->sinks[cookie - 1] = NULL;
    }
    LeaveCriticalSection(&master->cs);

    if (!events)
        return IMAPI_E_GENERIC;
    IDiscMasterProgressEvents_Release(events);
    return S_OK;
}

static HRESULT WINAPI disc_master_RecordDisc(IDiscMaster *iface, boolean simulate, boolean eject)
{
    HRESULT hr;

    TRACE("iface %p, simulate %d, eject %d.\n", iface, simulate, eject);

    if (FAILED(hr = disc_master_check(impl_from_IDiscMaster(iface), NULL)))
        return hr;
    return IMAPI_E_NOACTIVERECORDER;
}

static HRESULT WINAPI disc_master_Close(IDiscMaster *iface)
{
    struct disc_master *master = impl_from_IDiscMaster(iface);

    TRACE("iface %p.\n", iface);

    EnterCriticalSection(&master->cs);
    master->open = FALSE;
    LeaveCriticalSection(&master->cs);
    disc_master_release_sinks(master);
    return S_OK;
}

static const IDiscMasterVtbl disc_master_vtbl =
{
    disc_master_QueryInterface,
    disc_master_AddRef,
    disc_master_Release,
    disc_master_Open,
    disc_master_EnumDiscMasterFormats,
    disc_master_GetActiveDiscMasterFormat,
    disc_master_SetActiveDiscMasterFormat,
    disc_master_EnumDiscRecorders,
    disc_master_GetActiveDiscRecorder,
    disc_master_SetActiveDiscRecorder,
    disc_master_ClearFormatContent,
    disc_master_ProgressAdvise,
    disc_master_ProgressUnadvise,
    disc_master_RecordDisc,
    disc_master_Close,
};

static HRESULT WINAPI redbook_QueryInterface(IRedbookDiscMaster *iface, REFIID iid, void **out)
{
    return IDiscMaster_QueryInterface(&impl_from_IRedbookDiscMaster(iface)->IDiscMaster_iface, iid, out);
}

static ULONG WINAPI redbook_AddRef(IRedbookDiscMaster *iface)
{
    return IDiscMaster_AddRef(&impl_from_IRedbookDiscMaster(iface)->IDiscMaster_iface);
}

static ULONG WINAPI redbook_Release(IRedbookDiscMaster *iface)
{
    return IDiscMaster_Release(&impl_from_IRedbookDiscMaster(iface)->IDiscMaster_iface);
}

/* Every method fails unless its format is the active one */
static HRESULT redbook_get(IRedbookDiscMaster *iface, LONG *value, LONG result)
{
    HRESULT hr;

    TRACE("iface %p, value %p.\n", iface, value);

    if (!value)
        return E_POINTER;
    if (SUCCEEDED(hr = disc_master_check(impl_from_IRedbookDiscMaster(iface), &IID_IRedbookDiscMaster)))
        *value = result;
    return hr;
}

static HRESULT WINAPI redbook_GetTotalAudioTracks(IRedbookDiscMaster *iface, LONG *value)
{
    return redbook_get(iface, value, 0);
}

static HRESULT WINAPI redbook_GetTotalAudioBlocks(IRedbookDiscMaster *iface, LONG *value)
{
    return redbook_get(iface, value, DISC_BLOCKS);
}

static HRESULT WINAPI redbook_GetUsedAudioBlocks(IRedbookDiscMaster *iface, LONG *value)
{
    return redbook_get(iface, value, 0);
}

static HRESULT WINAPI redbook_GetAvailableAudioTrackBlocks(IRedbookDiscMaster *iface, LONG *value)
{
    return redbook_get(iface, value, DISC_BLOCKS);
}

static HRESULT WINAPI redbook_GetAudioBlockSize(IRedbookDiscMaster *iface, LONG *value)
{
    return redbook_get(iface, value, AUDIO_BLOCK_SIZE);
}

static HRESULT WINAPI redbook_CreateAudioTrack(IRedbookDiscMaster *iface, LONG blocks)
{
    HRESULT hr;

    TRACE("iface %p.\n", iface);

    if (FAILED(hr = disc_master_check(impl_from_IRedbookDiscMaster(iface), &IID_IRedbookDiscMaster)))
        return hr;
    return IMAPI_E_NOACTIVERECORDER;
}

static HRESULT WINAPI redbook_AddAudioTrackBlocks(IRedbookDiscMaster *iface, BYTE *data, LONG size)
{
    HRESULT hr;

    TRACE("iface %p.\n", iface);

    if (!data)
        return E_NULL_REFERENCE;
    if (FAILED(hr = disc_master_check(impl_from_IRedbookDiscMaster(iface), &IID_IRedbookDiscMaster)))
        return hr;
    return IMAPI_E_TRACKNOTOPEN;
}

static HRESULT WINAPI redbook_CloseAudioTrack(IRedbookDiscMaster *iface)
{
    HRESULT hr;

    TRACE("iface %p.\n", iface);

    if (FAILED(hr = disc_master_check(impl_from_IRedbookDiscMaster(iface), &IID_IRedbookDiscMaster)))
        return hr;
    return IMAPI_E_TRACKNOTOPEN;
}

static const IRedbookDiscMasterVtbl redbook_vtbl =
{
    redbook_QueryInterface,
    redbook_AddRef,
    redbook_Release,
    redbook_GetTotalAudioTracks,
    redbook_GetTotalAudioBlocks,
    redbook_GetUsedAudioBlocks,
    redbook_GetAvailableAudioTrackBlocks,
    redbook_GetAudioBlockSize,
    redbook_CreateAudioTrack,
    redbook_AddAudioTrackBlocks,
    redbook_CloseAudioTrack,
};

static HRESULT WINAPI joliet_QueryInterface(IJolietDiscMaster *iface, REFIID iid, void **out)
{
    return IDiscMaster_QueryInterface(&impl_from_IJolietDiscMaster(iface)->IDiscMaster_iface, iid, out);
}

static ULONG WINAPI joliet_AddRef(IJolietDiscMaster *iface)
{
    return IDiscMaster_AddRef(&impl_from_IJolietDiscMaster(iface)->IDiscMaster_iface);
}

static ULONG WINAPI joliet_Release(IJolietDiscMaster *iface)
{
    return IDiscMaster_Release(&impl_from_IJolietDiscMaster(iface)->IDiscMaster_iface);
}

/* Every method fails unless its format is the active one */
static HRESULT joliet_get(IJolietDiscMaster *iface, LONG *value, LONG result)
{
    HRESULT hr;

    TRACE("iface %p, value %p.\n", iface, value);

    if (!value)
        return E_POINTER;
    if (SUCCEEDED(hr = disc_master_check(impl_from_IJolietDiscMaster(iface), &IID_IJolietDiscMaster)))
        *value = result;
    return hr;
}

static HRESULT WINAPI joliet_GetTotalDataBlocks(IJolietDiscMaster *iface, LONG *value)
{
    return joliet_get(iface, value, DISC_BLOCKS);
}

static HRESULT WINAPI joliet_GetUsedDataBlocks(IJolietDiscMaster *iface, LONG *value)
{
    return joliet_get(iface, value, JOLIET_EMPTY_BLOCKS);
}

static HRESULT WINAPI joliet_GetDataBlockSize(IJolietDiscMaster *iface, LONG *value)
{
    return joliet_get(iface, value, DATA_BLOCK_SIZE);
}

static HRESULT WINAPI joliet_AddData(IJolietDiscMaster *iface, IStorage *storage, LONG overwrite)
{
    HRESULT hr;

    TRACE("iface %p.\n", iface);

    if (!storage)
        return E_NULL_REFERENCE;
    if (FAILED(hr = disc_master_check(impl_from_IJolietDiscMaster(iface), &IID_IJolietDiscMaster)))
        return hr;
    return IMAPI_E_NOACTIVERECORDER;
}

static HRESULT WINAPI joliet_GetJolietProperties(IJolietDiscMaster *iface, IPropertyStorage **properties)
{
    HRESULT hr;

    TRACE("iface %p.\n", iface);

    if (!properties)
        return E_NULL_REFERENCE;
    *properties = NULL;
    if (FAILED(hr = disc_master_check(impl_from_IJolietDiscMaster(iface), &IID_IJolietDiscMaster)))
        return hr;
    return E_NOTIMPL;
}

static HRESULT WINAPI joliet_SetJolietProperties(IJolietDiscMaster *iface, IPropertyStorage *properties)
{
    HRESULT hr;

    TRACE("iface %p.\n", iface);

    if (!properties)
        return E_NULL_REFERENCE;
    if (FAILED(hr = disc_master_check(impl_from_IJolietDiscMaster(iface), &IID_IJolietDiscMaster)))
        return hr;
    return E_NOTIMPL;
}

static const IJolietDiscMasterVtbl joliet_vtbl =
{
    joliet_QueryInterface,
    joliet_AddRef,
    joliet_Release,
    joliet_GetTotalDataBlocks,
    joliet_GetUsedDataBlocks,
    joliet_GetDataBlockSize,
    joliet_AddData,
    joliet_GetJolietProperties,
    joliet_SetJolietProperties,
};

static HRESULT disc_master_create(REFIID iid, void **out)
{
    struct disc_master *master;
    HRESULT hr;

    if (!(master = calloc(1, sizeof(*master))))
        return E_OUTOFMEMORY;

    master->IDiscMaster_iface.lpVtbl = &disc_master_vtbl;
    master->IRedbookDiscMaster_iface.lpVtbl = &redbook_vtbl;
    master->IJolietDiscMaster_iface.lpVtbl = &joliet_vtbl;
    master->ref = 1;
    InitializeCriticalSection(&master->cs);
    InterlockedIncrement(&module_ref);

    hr = IDiscMaster_QueryInterface(&master->IDiscMaster_iface, iid, out);
    IDiscMaster_Release(&master->IDiscMaster_iface);
    return hr;
}

/* Class factory */

static HRESULT WINAPI class_factory_QueryInterface(IClassFactory *iface, REFIID iid, void **out)
{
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

    *out = NULL;
    if (outer)
        return CLASS_E_NOAGGREGATION;
    return disc_master_create(iid, out);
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

static IClassFactory class_factory = {&class_factory_vtbl};

HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **out)
{
    TRACE("clsid %s, iid %s, out %p.\n", debugstr_guid(clsid), debugstr_guid(iid), out);

    if (IsEqualGUID(clsid, &CLSID_MSDiscMasterObj))
        return IClassFactory_QueryInterface(&class_factory, iid, out);

    *out = NULL;
    return CLASS_E_CLASSNOTAVAILABLE;
}

HRESULT WINAPI DllCanUnloadNow(void)
{
    return module_ref ? S_FALSE : S_OK;
}
