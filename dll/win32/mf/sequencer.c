/*
 * PROJECT:     LiberNT Media Foundation
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Sequencer source: plays a list of topologies through one media source
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#define COBJMACROS

#include "mf_private.h"

#include "wine/debug.h"
#include "wine/list.h"

#ifdef __LIBERNT__
#include "../mfplat/marshal.h"
#endif

WINE_DEFAULT_DEBUG_CHANNEL(mfplat);

/* Marks a presentation descriptor with the segment it was made for. */
static const GUID SEQUENCER_PD_ELEMENTID = {0x5d3e2f1a, 0x7c46, 0x4b0e, {0x9a, 0x41, 0x36, 0xd2, 0x8b, 0x1f, 0x60, 0xc7}};

struct sequencer_element
{
    struct list entry;
    MFSequencerElementId id;
    DWORD flags;
    IMFTopology *topology;
    IMFMediaSource *source;
    IMFPresentationDescriptor *pd;
};

/*
 * The sequencer stands in for the sources of all its topologies. One segment is active at
 * a time; the events of its real source are passed on as the sequencer's own. As soon as a
 * segment starts, the next one is announced with MENewPresentation, and the application
 * queues its topology on the session.
 */
struct sequencer
{
    IMFSequencerSource IMFSequencerSource_iface;
    IMFMediaSourceTopologyProvider IMFMediaSourceTopologyProvider_iface;
    IMFMediaSource IMFMediaSource_iface;
    IMFGetService IMFGetService_iface;
    IMFAsyncCallback events_callback;
    LONG refcount;
    CRITICAL_SECTION cs;
    IMFMediaEventQueue *event_queue;
    struct list elements;
    MFSequencerElementId last_id;
    MFSequencerElementId active_id;
    MFSequencerElementId announced_id;
    /* Kept apart from the element, which can be deleted while it plays. */
    IMFMediaSource *active_source;
    BOOL shut_down;
};

static struct sequencer *impl_from_IMFSequencerSource(IMFSequencerSource *iface)
{
    return CONTAINING_RECORD(iface, struct sequencer, IMFSequencerSource_iface);
}

static struct sequencer *impl_from_IMFMediaSourceTopologyProvider(IMFMediaSourceTopologyProvider *iface)
{
    return CONTAINING_RECORD(iface, struct sequencer, IMFMediaSourceTopologyProvider_iface);
}

static struct sequencer *impl_from_IMFMediaSource(IMFMediaSource *iface)
{
    return CONTAINING_RECORD(iface, struct sequencer, IMFMediaSource_iface);
}

static struct sequencer *impl_from_IMFGetService(IMFGetService *iface)
{
    return CONTAINING_RECORD(iface, struct sequencer, IMFGetService_iface);
}

static struct sequencer *impl_from_events_callback(IMFAsyncCallback *iface)
{
    return CONTAINING_RECORD(iface, struct sequencer, events_callback);
}

static struct sequencer_element *sequencer_get_element(struct sequencer *sequencer, MFSequencerElementId id)
{
    struct sequencer_element *element;

    LIST_FOR_EACH_ENTRY(element, &sequencer->elements, struct sequencer_element, entry)
    {
        if (element->id == id)
            return element;
    }

    return NULL;
}

/* Identifiers only grow, so this also works once the given segment has been deleted. */
static struct sequencer_element *sequencer_get_next_element(struct sequencer *sequencer, MFSequencerElementId id)
{
    struct sequencer_element *element;

    LIST_FOR_EACH_ENTRY(element, &sequencer->elements, struct sequencer_element, entry)
    {
        if (element->id > id)
            return element;
    }

    return NULL;
}

static void sequencer_element_clear(struct sequencer_element *element)
{
    if (element->topology)
        IMFTopology_Release(element->topology);
    if (element->source)
        IMFMediaSource_Release(element->source);
    if (element->pd)
        IMFPresentationDescriptor_Release(element->pd);
    element->topology = NULL;
    element->source = NULL;
    element->pd = NULL;
}

static void sequencer_element_free(struct sequencer_element *element)
{
    sequencer_element_clear(element);
    free(element);
}

static HRESULT sequencer_element_set_topology(struct sequencer_element *element, IMFTopology *topology)
{
    struct sequencer_element updated = {0};
    IMFTopologyNode *node;
    WORD i, count;
    HRESULT hr;

    if (FAILED(hr = IMFTopology_GetNodeCount(topology, &count)))
        return hr;

    for (i = 0; i < count && SUCCEEDED(hr); ++i)
    {
        IMFMediaSource *source;

        if (FAILED(hr = IMFTopology_GetNode(topology, i, &node)))
            break;

        if (topology_node_get_type(node) != MF_TOPOLOGY_SOURCESTREAM_NODE)
        {
            IMFTopologyNode_Release(node);
            continue;
        }

        if (SUCCEEDED(hr = IMFTopologyNode_GetUnknown(node, &MF_TOPONODE_SOURCE, &IID_IMFMediaSource, (void **)&source)))
        {
            if (!updated.source)
            {
                updated.source = source;
                hr = IMFTopologyNode_GetUnknown(node, &MF_TOPONODE_PRESENTATION_DESCRIPTOR,
                        &IID_IMFPresentationDescriptor, (void **)&updated.pd);
            }
            else
            {
                if (updated.source != source)
                {
                    FIXME("Topology %p uses more than one source.\n", topology);
                    hr = E_NOTIMPL;
                }
                IMFMediaSource_Release(source);
            }
        }

        if (SUCCEEDED(hr))
            hr = IMFTopologyNode_SetUINT32(node, &MF_TOPONODE_SEQUENCE_ELEMENTID, element->id);

        IMFTopologyNode_Release(node);
    }

    if (SUCCEEDED(hr) && !updated.source)
        hr = MF_E_TOPO_MISSING_SOURCE;

    if (FAILED(hr))
    {
        sequencer_element_clear(&updated);
        return hr;
    }

    IMFTopology_AddRef(topology);
    sequencer_element_clear(element);
    element->topology = topology;
    element->source = updated.source;
    element->pd = updated.pd;

    return S_OK;
}

static HRESULT sequencer_create_pd(struct sequencer_element *element, IMFPresentationDescriptor **pd)
{
    HRESULT hr;

    if (FAILED(hr = IMFPresentationDescriptor_Clone(element->pd, pd)))
        return hr;

    if (FAILED(hr = IMFPresentationDescriptor_SetUINT32(*pd, &SEQUENCER_PD_ELEMENTID, element->id)))
    {
        IMFPresentationDescriptor_Release(*pd);
        *pd = NULL;
    }

    return hr;
}

static HRESULT sequencer_get_pd_element(struct sequencer *sequencer, IMFPresentationDescriptor *pd,
        struct sequencer_element **element)
{
    UINT32 id;
    HRESULT hr;

    if (!pd)
        return E_INVALIDARG;

    if (FAILED(hr = IMFPresentationDescriptor_GetUINT32(pd, &SEQUENCER_PD_ELEMENTID, &id)))
        return hr;

    if (!(*element = sequencer_get_element(sequencer, id)))
        return MF_E_SEQUENCER_UNKNOWN_SEGMENT_ID;

    return S_OK;
}

static void sequencer_announce(struct sequencer *sequencer, struct sequencer_element *element)
{
    IMFPresentationDescriptor *pd;
    HRESULT hr;

    if (FAILED(hr = sequencer_create_pd(element, &pd)))
    {
        WARN("Failed to create a presentation descriptor, hr %#lx.\n", hr);
        return;
    }

    TRACE("%p, announcing segment %#lx.\n", sequencer, element->id);

    sequencer->announced_id = element->id;
    IMFMediaEventQueue_QueueEventParamUnk(sequencer->event_queue, MENewPresentation, &GUID_NULL, S_OK, (IUnknown *)pd);
    IMFPresentationDescriptor_Release(pd);
}

/* Announce what follows the playing segment, unless that was done already. */
static void sequencer_announce_next(struct sequencer *sequencer)
{
    struct sequencer_element *active, *next;

    if (!sequencer->active_id || sequencer->announced_id > sequencer->active_id)
        return;

    active = sequencer_get_element(sequencer, sequencer->active_id);
    if (active && active->flags & SequencerTopologyFlags_Last)
        return;

    if ((next = sequencer_get_next_element(sequencer, sequencer->active_id)))
        sequencer_announce(sequencer, next);
}

static HRESULT WINAPI sequencer_QueryInterface(IMFSequencerSource *iface, REFIID riid, void **out)
{
    struct sequencer *sequencer = impl_from_IMFSequencerSource(iface);

    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), out);

#ifdef __LIBERNT__
    if (IsEqualIID(riid, &IID_IMarshal))
        return mf_create_marshaler(iface, out);
#endif

    if (IsEqualIID(riid, &IID_IMFSequencerSource)
            || IsEqualIID(riid, &IID_IUnknown))
    {
        *out = &sequencer->IMFSequencerSource_iface;
    }
    else if (IsEqualIID(riid, &IID_IMFMediaSourceTopologyProvider))
    {
        *out = &sequencer->IMFMediaSourceTopologyProvider_iface;
    }
    else if (IsEqualIID(riid, &IID_IMFMediaSource)
            || IsEqualIID(riid, &IID_IMFMediaEventGenerator))
    {
        *out = &sequencer->IMFMediaSource_iface;
    }
    else if (IsEqualIID(riid, &IID_IMFGetService))
    {
        *out = &sequencer->IMFGetService_iface;
    }
    else
    {
        WARN("Unsupported %s.\n", debugstr_guid(riid));
        *out = NULL;
        return E_NOINTERFACE;
    }

    IUnknown_AddRef((IUnknown *)*out);
    return S_OK;
}

static ULONG WINAPI sequencer_AddRef(IMFSequencerSource *iface)
{
    struct sequencer *sequencer = impl_from_IMFSequencerSource(iface);
    ULONG refcount = InterlockedIncrement(&sequencer->refcount);

    TRACE("%p, refcount %lu.\n", iface, refcount);

    return refcount;
}

static void sequencer_remove_elements(struct sequencer *sequencer)
{
    struct sequencer_element *element, *next;

    LIST_FOR_EACH_ENTRY_SAFE(element, next, &sequencer->elements, struct sequencer_element, entry)
    {
        list_remove(&element->entry);
        sequencer_element_free(element);
    }

    if (sequencer->active_source)
        IMFMediaSource_Release(sequencer->active_source);
    sequencer->active_source = NULL;
}

static ULONG WINAPI sequencer_Release(IMFSequencerSource *iface)
{
    struct sequencer *sequencer = impl_from_IMFSequencerSource(iface);
    ULONG refcount = InterlockedDecrement(&sequencer->refcount);

    TRACE("%p, refcount %lu.\n", iface, refcount);

    if (!refcount)
    {
        sequencer_remove_elements(sequencer);
        IMFMediaEventQueue_Shutdown(sequencer->event_queue);
        IMFMediaEventQueue_Release(sequencer->event_queue);
        DeleteCriticalSection(&sequencer->cs);
        free(sequencer);
    }

    return refcount;
}

static HRESULT WINAPI sequencer_AppendTopology(IMFSequencerSource *iface, IMFTopology *topology,
        DWORD flags, MFSequencerElementId *id)
{
    struct sequencer *sequencer = impl_from_IMFSequencerSource(iface);
    struct sequencer_element *element;
    HRESULT hr = MF_E_SHUTDOWN;

    TRACE("%p, %p, %#lx, %p.\n", iface, topology, flags, id);

    if (!topology)
        return E_INVALIDARG;

    if (!(element = calloc(1, sizeof(*element))))
        return E_OUTOFMEMORY;

    EnterCriticalSection(&sequencer->cs);

    if (!sequencer->shut_down)
    {
        element->id = sequencer->last_id + 1;
        element->flags = flags;

        if (SUCCEEDED(hr = sequencer_element_set_topology(element, topology)))
        {
            sequencer->last_id = element->id;
            list_add_tail(&sequencer->elements, &element->entry);
            if (id)
                *id = element->id;
            sequencer_announce_next(sequencer);
        }
    }

    LeaveCriticalSection(&sequencer->cs);

    if (FAILED(hr))
        free(element);

    return hr;
}

static HRESULT WINAPI sequencer_DeleteTopology(IMFSequencerSource *iface, MFSequencerElementId id)
{
    struct sequencer *sequencer = impl_from_IMFSequencerSource(iface);
    struct sequencer_element *element = NULL;
    HRESULT hr = S_OK;

    TRACE("%p, %#lx.\n", iface, id);

    EnterCriticalSection(&sequencer->cs);

    if (sequencer->shut_down)
        hr = MF_E_SHUTDOWN;
    else if (!(element = sequencer_get_element(sequencer, id)))
        hr = MF_E_SEQUENCER_UNKNOWN_SEGMENT_ID;
    else
        list_remove(&element->entry);

    LeaveCriticalSection(&sequencer->cs);

    if (element)
        sequencer_element_free(element);

    return hr;
}

static HRESULT WINAPI sequencer_GetPresentationContext(IMFSequencerSource *iface,
        IMFPresentationDescriptor *pd, MFSequencerElementId *id, IMFTopology **topology)
{
    struct sequencer *sequencer = impl_from_IMFSequencerSource(iface);
    struct sequencer_element *element;
    HRESULT hr;

    TRACE("%p, %p, %p, %p.\n", iface, pd, id, topology);

    EnterCriticalSection(&sequencer->cs);

    if (sequencer->shut_down)
    {
        hr = MF_E_SHUTDOWN;
    }
    else if (SUCCEEDED(hr = sequencer_get_pd_element(sequencer, pd, &element)))
    {
        if (id)
            *id = element->id;
        if (topology)
        {
            *topology = element->topology;
            IMFTopology_AddRef(*topology);
        }
    }

    LeaveCriticalSection(&sequencer->cs);

    return hr;
}

static HRESULT WINAPI sequencer_UpdateTopology(IMFSequencerSource *iface, MFSequencerElementId id,
        IMFTopology *topology)
{
    struct sequencer *sequencer = impl_from_IMFSequencerSource(iface);
    struct sequencer_element *element;
    PROPVARIANT value;
    HRESULT hr;

    TRACE("%p, %#lx, %p.\n", iface, id, topology);

    if (!topology)
        return E_INVALIDARG;

    EnterCriticalSection(&sequencer->cs);

    if (sequencer->shut_down)
    {
        LeaveCriticalSection(&sequencer->cs);
        return MF_E_SHUTDOWN;
    }

    /* The outcome is only reported with the event. */
    if ((element = sequencer_get_element(sequencer, id)))
        hr = sequencer_element_set_topology(element, topology);
    else
        hr = MF_E_SEQUENCER_UNKNOWN_SEGMENT_ID;

    value.vt = VT_UI4;
    value.ulVal = id;
    IMFMediaEventQueue_QueueEventParamVar(sequencer->event_queue, MESequencerSourceTopologyUpdated,
            &GUID_NULL, hr, &value);

    LeaveCriticalSection(&sequencer->cs);

    return S_OK;
}

static HRESULT WINAPI sequencer_UpdateTopologyFlags(IMFSequencerSource *iface, MFSequencerElementId id, DWORD flags)
{
    struct sequencer *sequencer = impl_from_IMFSequencerSource(iface);
    struct sequencer_element *element;
    HRESULT hr = S_OK;

    TRACE("%p, %#lx, %#lx.\n", iface, id, flags);

    EnterCriticalSection(&sequencer->cs);

    if (sequencer->shut_down)
    {
        hr = MF_E_SHUTDOWN;
    }
    else if ((element = sequencer_get_element(sequencer, id)))
    {
        element->flags = flags;
        sequencer_announce_next(sequencer);
    }
    else
    {
        hr = MF_E_SEQUENCER_UNKNOWN_SEGMENT_ID;
    }

    LeaveCriticalSection(&sequencer->cs);

    return hr;
}

static const IMFSequencerSourceVtbl sequencer_vtbl =
{
    sequencer_QueryInterface,
    sequencer_AddRef,
    sequencer_Release,
    sequencer_AppendTopology,
    sequencer_DeleteTopology,
    sequencer_GetPresentationContext,
    sequencer_UpdateTopology,
    sequencer_UpdateTopologyFlags,
};

static HRESULT WINAPI sequencer_topology_provider_QueryInterface(IMFMediaSourceTopologyProvider *iface, REFIID riid,
        void **obj)
{
    struct sequencer *sequencer = impl_from_IMFMediaSourceTopologyProvider(iface);
    return IMFSequencerSource_QueryInterface(&sequencer->IMFSequencerSource_iface, riid, obj);
}

static ULONG WINAPI sequencer_topology_provider_AddRef(IMFMediaSourceTopologyProvider *iface)
{
    struct sequencer *sequencer = impl_from_IMFMediaSourceTopologyProvider(iface);
    return IMFSequencerSource_AddRef(&sequencer->IMFSequencerSource_iface);
}

static ULONG WINAPI sequencer_topology_provider_Release(IMFMediaSourceTopologyProvider *iface)
{
    struct sequencer *sequencer = impl_from_IMFMediaSourceTopologyProvider(iface);
    return IMFSequencerSource_Release(&sequencer->IMFSequencerSource_iface);
}

/* The topology that plays a segment is a copy, with the sequencer in the place of the real source. */
static HRESULT sequencer_create_topology(struct sequencer *sequencer, struct sequencer_element *element,
        IMFPresentationDescriptor *pd, IMFTopology **ret)
{
    IMFTopologyNode *node;
    IMFTopology *topology;
    WORD i, count = 0;
    UINT64 start;
    HRESULT hr;

    if (FAILED(hr = MFCreateTopology(&topology)))
        return hr;

    if (SUCCEEDED(hr = IMFTopology_CloneFrom(topology, element->topology)))
        hr = IMFTopology_GetNodeCount(topology, &count);

    for (i = 0; i < count && SUCCEEDED(hr); ++i)
    {
        if (FAILED(hr = IMFTopology_GetNode(topology, i, &node)))
            break;

        if (topology_node_get_type(node) == MF_TOPOLOGY_SOURCESTREAM_NODE)
        {
            hr = IMFTopologyNode_SetUnknown(node, &MF_TOPONODE_SOURCE, (IUnknown *)&sequencer->IMFMediaSource_iface);
            if (SUCCEEDED(hr))
                hr = IMFTopologyNode_SetUnknown(node, &MF_TOPONODE_PRESENTATION_DESCRIPTOR, (IUnknown *)pd);
            if (SUCCEEDED(hr) && FAILED(IMFTopologyNode_GetUINT64(node, &MF_TOPONODE_MEDIASTART, &start)))
                hr = IMFTopologyNode_SetUINT64(node, &MF_TOPONODE_MEDIASTART, 0);
        }

        IMFTopologyNode_Release(node);
    }

    if (FAILED(hr))
    {
        IMFTopology_Release(topology);
        return hr;
    }

    *ret = topology;
    return S_OK;
}

static HRESULT WINAPI sequencer_topology_provider_GetMediaSourceTopology(IMFMediaSourceTopologyProvider *iface,
        IMFPresentationDescriptor *pd, IMFTopology **topology)
{
    struct sequencer *sequencer = impl_from_IMFMediaSourceTopologyProvider(iface);
    struct sequencer_element *element;
    HRESULT hr;

    TRACE("%p, %p, %p.\n", iface, pd, topology);

    if (!topology)
        return E_POINTER;

    EnterCriticalSection(&sequencer->cs);

    if (sequencer->shut_down)
        hr = MF_E_SHUTDOWN;
    else if (SUCCEEDED(hr = sequencer_get_pd_element(sequencer, pd, &element)))
        hr = sequencer_create_topology(sequencer, element, pd, topology);

    LeaveCriticalSection(&sequencer->cs);

    return hr;
}

static const IMFMediaSourceTopologyProviderVtbl sequencer_topology_provider_vtbl =
{
    sequencer_topology_provider_QueryInterface,
    sequencer_topology_provider_AddRef,
    sequencer_topology_provider_Release,
    sequencer_topology_provider_GetMediaSourceTopology,
};

static HRESULT WINAPI sequencer_source_QueryInterface(IMFMediaSource *iface, REFIID riid, void **obj)
{
    struct sequencer *sequencer = impl_from_IMFMediaSource(iface);
    return IMFSequencerSource_QueryInterface(&sequencer->IMFSequencerSource_iface, riid, obj);
}

static ULONG WINAPI sequencer_source_AddRef(IMFMediaSource *iface)
{
    struct sequencer *sequencer = impl_from_IMFMediaSource(iface);
    return IMFSequencerSource_AddRef(&sequencer->IMFSequencerSource_iface);
}

static ULONG WINAPI sequencer_source_Release(IMFMediaSource *iface)
{
    struct sequencer *sequencer = impl_from_IMFMediaSource(iface);
    return IMFSequencerSource_Release(&sequencer->IMFSequencerSource_iface);
}

/* The event queue has its own lock, and reports a shutdown by itself. */
static HRESULT WINAPI sequencer_source_GetEvent(IMFMediaSource *iface, DWORD flags, IMFMediaEvent **event)
{
    struct sequencer *sequencer = impl_from_IMFMediaSource(iface);

    TRACE("%p, %#lx, %p.\n", iface, flags, event);

    return IMFMediaEventQueue_GetEvent(sequencer->event_queue, flags, event);
}

static HRESULT WINAPI sequencer_source_BeginGetEvent(IMFMediaSource *iface, IMFAsyncCallback *callback, IUnknown *state)
{
    struct sequencer *sequencer = impl_from_IMFMediaSource(iface);

    TRACE("%p, %p, %p.\n", iface, callback, state);

    return IMFMediaEventQueue_BeginGetEvent(sequencer->event_queue, callback, state);
}

static HRESULT WINAPI sequencer_source_EndGetEvent(IMFMediaSource *iface, IMFAsyncResult *result, IMFMediaEvent **event)
{
    struct sequencer *sequencer = impl_from_IMFMediaSource(iface);

    TRACE("%p, %p, %p.\n", iface, result, event);

    return IMFMediaEventQueue_EndGetEvent(sequencer->event_queue, result, event);
}

static HRESULT WINAPI sequencer_source_QueueEvent(IMFMediaSource *iface, MediaEventType event_type, REFGUID ext_type,
        HRESULT hr, const PROPVARIANT *value)
{
    struct sequencer *sequencer = impl_from_IMFMediaSource(iface);

    TRACE("%p, %lu, %s, %#lx, %p.\n", iface, event_type, debugstr_guid(ext_type), hr, value);

    return IMFMediaEventQueue_QueueEventParamVar(sequencer->event_queue, event_type, ext_type, hr, value);
}

/* Takes a reference to the source in use: the playing one, or the one that would play first. */
static HRESULT sequencer_get_source(struct sequencer *sequencer, IMFMediaSource **source)
{
    struct sequencer_element *element;
    HRESULT hr = S_OK;

    *source = NULL;

    EnterCriticalSection(&sequencer->cs);

    if (sequencer->shut_down)
        hr = MF_E_SHUTDOWN;
    else if (sequencer->active_source)
        *source = sequencer->active_source;
    else if ((element = sequencer_get_next_element(sequencer, 0)))
        *source = element->source;

    if (*source)
        IMFMediaSource_AddRef(*source);

    LeaveCriticalSection(&sequencer->cs);

    return hr;
}

static HRESULT WINAPI sequencer_source_GetCharacteristics(IMFMediaSource *iface, DWORD *flags)
{
    struct sequencer *sequencer = impl_from_IMFMediaSource(iface);
    IMFMediaSource *source;
    HRESULT hr;

    TRACE("%p, %p.\n", iface, flags);

    if (FAILED(hr = sequencer_get_source(sequencer, &source)))
        return hr;

    *flags = 0;
    if (source)
    {
        hr = IMFMediaSource_GetCharacteristics(source, flags);
        IMFMediaSource_Release(source);
    }

    return hr;
}

static HRESULT WINAPI sequencer_source_CreatePresentationDescriptor(IMFMediaSource *iface, IMFPresentationDescriptor **pd)
{
    struct sequencer *sequencer = impl_from_IMFMediaSource(iface);
    struct sequencer_element *element;
    HRESULT hr;

    TRACE("%p, %p.\n", iface, pd);

    EnterCriticalSection(&sequencer->cs);

    if (sequencer->shut_down)
        hr = MF_E_SHUTDOWN;
    else if ((element = sequencer_get_next_element(sequencer, 0)))
        hr = sequencer_create_pd(element, pd);
    else
        hr = E_POINTER;

    LeaveCriticalSection(&sequencer->cs);

    return hr;
}

static HRESULT sequencer_queue_canceled_start(struct sequencer *sequencer)
{
    IMFMediaEvent *event;
    HRESULT hr;

    if (FAILED(hr = MFCreateMediaEvent(MESourceStarted, &GUID_NULL, S_OK, NULL, &event)))
        return hr;

    IMFMediaEvent_SetUINT32(event, &MF_EVENT_SOURCE_FAKE_START, 1);
    IMFMediaEvent_SetUINT32(event, &MF_EVENT_SOURCE_TOPOLOGY_CANCELED, 1);
    hr = IMFMediaEventQueue_QueueEvent(sequencer->event_queue, event);
    IMFMediaEvent_Release(event);

    return hr;
}

static HRESULT WINAPI sequencer_source_Start(IMFMediaSource *iface, IMFPresentationDescriptor *pd,
        const GUID *time_format, const PROPVARIANT *position)
{
    struct sequencer *sequencer = impl_from_IMFMediaSource(iface);
    struct sequencer_element *element, *target;
    IMFMediaSource *source = NULL;
    MFSequencerElementId id;
    PROPVARIANT offset;
    HRESULT hr;

    TRACE("%p, %p, %s, %s.\n", iface, pd, debugstr_guid(time_format), debugstr_propvar(position));

    EnterCriticalSection(&sequencer->cs);

    if (sequencer->shut_down)
    {
        hr = MF_E_SHUTDOWN;
        goto done;
    }

    if (FAILED(hr = sequencer_get_pd_element(sequencer, pd, &element)))
        goto done;

    if (time_format && IsEqualGUID(time_format, &MF_TIME_FORMAT_SEGMENT_OFFSET))
    {
        if (!sequencer_get_segment_offset(position, &id, &offset.hVal.QuadPart)
                || !(target = sequencer_get_element(sequencer, id)))
        {
            hr = MF_E_INVALID_POSITION;
            goto done;
        }

        if (target != element)
        {
            /* Another segment is wanted: this one is called off, and the other one announced. */
            sequencer->active_id = 0;
            sequencer_announce(sequencer, target);
            hr = sequencer_queue_canceled_start(sequencer);
            goto done;
        }

        offset.vt = VT_I8;
        position = &offset;
        time_format = &GUID_NULL;
    }

    source = element->source;
    IMFMediaSource_AddRef(source);

    /* A new round of announcements starts with every start of another segment. */
    if (sequencer->active_id != element->id)
        sequencer->announced_id = 0;
    sequencer->active_id = element->id;

    if (sequencer->active_source != source)
    {
        if (sequencer->active_source)
            IMFMediaSource_Release(sequencer->active_source);
        sequencer->active_source = source;
        IMFMediaSource_AddRef(source);
    }

done:
    LeaveCriticalSection(&sequencer->cs);

    if (!source)
        return hr;

    /* Subscribing again to a source that is being listened to already does no harm. */
    if (SUCCEEDED(hr = IMFMediaSource_BeginGetEvent(source, &sequencer->events_callback, (IUnknown *)source)))
        hr = IMFMediaSource_Start(source, pd, time_format, position);
    IMFMediaSource_Release(source);

    return hr;
}

static HRESULT WINAPI sequencer_source_Stop(IMFMediaSource *iface)
{
    struct sequencer *sequencer = impl_from_IMFMediaSource(iface);
    IMFMediaSource *source;
    HRESULT hr;

    TRACE("%p.\n", iface);

    if (FAILED(hr = sequencer_get_source(sequencer, &source)))
        return hr;

    if (!source)
        return IMFMediaEventQueue_QueueEventParamVar(sequencer->event_queue, MESourceStopped, &GUID_NULL, S_OK, NULL);

    hr = IMFMediaSource_Stop(source);
    IMFMediaSource_Release(source);

    return hr;
}

static HRESULT WINAPI sequencer_source_Pause(IMFMediaSource *iface)
{
    struct sequencer *sequencer = impl_from_IMFMediaSource(iface);
    IMFMediaSource *source;
    HRESULT hr;

    TRACE("%p.\n", iface);

    if (FAILED(hr = sequencer_get_source(sequencer, &source)))
        return hr;

    if (!source)
        return MF_E_INVALIDREQUEST;

    hr = IMFMediaSource_Pause(source);
    IMFMediaSource_Release(source);

    return hr;
}

static HRESULT WINAPI sequencer_source_Shutdown(IMFMediaSource *iface)
{
    struct sequencer *sequencer = impl_from_IMFMediaSource(iface);
    struct sequencer_element *element, *next;
    struct list elements;

    TRACE("%p.\n", iface);

    list_init(&elements);

    EnterCriticalSection(&sequencer->cs);

    if (sequencer->shut_down)
    {
        LeaveCriticalSection(&sequencer->cs);
        return MF_E_SHUTDOWN;
    }

    sequencer->shut_down = TRUE;
    list_move_tail(&elements, &sequencer->elements);
    IMFMediaEventQueue_Shutdown(sequencer->event_queue);

    LeaveCriticalSection(&sequencer->cs);

    LIST_FOR_EACH_ENTRY_SAFE(element, next, &elements, struct sequencer_element, entry)
    {
        IMFMediaSource_Shutdown(element->source);
        list_remove(&element->entry);
        sequencer_element_free(element);
    }

    /* The playing segment may have been deleted. */
    if (sequencer->active_source)
        IMFMediaSource_Shutdown(sequencer->active_source);

    return S_OK;
}

static const IMFMediaSourceVtbl sequencer_source_vtbl =
{
    sequencer_source_QueryInterface,
    sequencer_source_AddRef,
    sequencer_source_Release,
    sequencer_source_GetEvent,
    sequencer_source_BeginGetEvent,
    sequencer_source_EndGetEvent,
    sequencer_source_QueueEvent,
    sequencer_source_GetCharacteristics,
    sequencer_source_CreatePresentationDescriptor,
    sequencer_source_Start,
    sequencer_source_Stop,
    sequencer_source_Pause,
    sequencer_source_Shutdown,
};

static HRESULT WINAPI sequencer_get_service_QueryInterface(IMFGetService *iface, REFIID riid, void **obj)
{
    struct sequencer *sequencer = impl_from_IMFGetService(iface);
    return IMFSequencerSource_QueryInterface(&sequencer->IMFSequencerSource_iface, riid, obj);
}

static ULONG WINAPI sequencer_get_service_AddRef(IMFGetService *iface)
{
    struct sequencer *sequencer = impl_from_IMFGetService(iface);
    return IMFSequencerSource_AddRef(&sequencer->IMFSequencerSource_iface);
}

static ULONG WINAPI sequencer_get_service_Release(IMFGetService *iface)
{
    struct sequencer *sequencer = impl_from_IMFGetService(iface);
    return IMFSequencerSource_Release(&sequencer->IMFSequencerSource_iface);
}

static HRESULT WINAPI sequencer_get_service_GetService(IMFGetService *iface, REFGUID service, REFIID riid, void **obj)
{
    struct sequencer *sequencer = impl_from_IMFGetService(iface);
    IMFMediaSource *source;
    HRESULT hr;

    TRACE("%p, %s, %s, %p.\n", iface, debugstr_guid(service), debugstr_guid(riid), obj);

    *obj = NULL;

    if (FAILED(hr = sequencer_get_source(sequencer, &source)))
        return hr;

    if (!source)
        return MF_E_UNSUPPORTED_SERVICE;

    hr = MFGetService((IUnknown *)source, service, riid, obj);
    IMFMediaSource_Release(source);

    return hr;
}

static const IMFGetServiceVtbl sequencer_get_service_vtbl =
{
    sequencer_get_service_QueryInterface,
    sequencer_get_service_AddRef,
    sequencer_get_service_Release,
    sequencer_get_service_GetService,
};

static HRESULT WINAPI sequencer_events_callback_QueryInterface(IMFAsyncCallback *iface, REFIID riid, void **obj)
{
    if (IsEqualIID(riid, &IID_IMFAsyncCallback)
            || IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
        IMFAsyncCallback_AddRef(iface);
        return S_OK;
    }

    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI sequencer_events_callback_AddRef(IMFAsyncCallback *iface)
{
    struct sequencer *sequencer = impl_from_events_callback(iface);
    return IMFSequencerSource_AddRef(&sequencer->IMFSequencerSource_iface);
}

static ULONG WINAPI sequencer_events_callback_Release(IMFAsyncCallback *iface)
{
    struct sequencer *sequencer = impl_from_events_callback(iface);
    return IMFSequencerSource_Release(&sequencer->IMFSequencerSource_iface);
}

static HRESULT WINAPI sequencer_events_callback_GetParameters(IMFAsyncCallback *iface, DWORD *flags, DWORD *queue)
{
    return E_NOTIMPL;
}

/* Only the last segment, or one with nothing after it, ends the whole presentation. */
static BOOL sequencer_is_last(struct sequencer *sequencer)
{
    struct sequencer_element *active = sequencer_get_element(sequencer, sequencer->active_id);

    if (active && active->flags & SequencerTopologyFlags_Last)
        return TRUE;

    return !sequencer_get_next_element(sequencer, sequencer->active_id);
}

static void sequencer_forward_event(struct sequencer *sequencer, IMFMediaEvent *event)
{
    MediaEventType type = MEUnknown;

    IMFMediaEvent_GetType(event, &type);

    if (type == MEEndOfPresentation && !sequencer_is_last(sequencer))
    {
        IMFMediaEventQueue_QueueEventParamVar(sequencer->event_queue, MEEndOfPresentationSegment, &GUID_NULL, S_OK, NULL);
        return;
    }

    IMFMediaEventQueue_QueueEvent(sequencer->event_queue, event);

    if (type == MESourceStarted)
        sequencer_announce_next(sequencer);
}

static HRESULT WINAPI sequencer_events_callback_Invoke(IMFAsyncCallback *iface, IMFAsyncResult *result)
{
    struct sequencer *sequencer = impl_from_events_callback(iface);
    IMFMediaSource *source;
    IMFMediaEvent *event;
    IUnknown *state;
    HRESULT hr;

    if (FAILED(hr = IMFAsyncResult_GetState(result, &state)))
        return hr;

    /* This is the pointer that was given to BeginGetEvent(). */
    source = (IMFMediaSource *)state;

    if (SUCCEEDED(hr = IMFMediaSource_EndGetEvent(source, result, &event)))
    {
        EnterCriticalSection(&sequencer->cs);
        if (!sequencer->shut_down && sequencer->active_source == source)
            sequencer_forward_event(sequencer, event);
        LeaveCriticalSection(&sequencer->cs);

        IMFMediaEvent_Release(event);
        hr = IMFMediaSource_BeginGetEvent(source, iface, state);
    }

    if (FAILED(hr) && hr != MF_E_SHUTDOWN)
        WARN("Failed to listen to source %p, hr %#lx.\n", source, hr);

    IUnknown_Release(state);

    return S_OK;
}

static const IMFAsyncCallbackVtbl sequencer_events_callback_vtbl =
{
    sequencer_events_callback_QueryInterface,
    sequencer_events_callback_AddRef,
    sequencer_events_callback_Release,
    sequencer_events_callback_GetParameters,
    sequencer_events_callback_Invoke,
};

/***********************************************************************
 *      MFCreateSequencerSource (mf.@)
 */
HRESULT WINAPI MFCreateSequencerSource(IUnknown *reserved, IMFSequencerSource **source)
{
    struct sequencer *object;
    HRESULT hr;

    TRACE("%p, %p.\n", reserved, source);

    if (!source)
        return E_POINTER;

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;

    if (FAILED(hr = MFCreateEventQueue(&object->event_queue)))
    {
        free(object);
        return hr;
    }

    object->IMFSequencerSource_iface.lpVtbl = &sequencer_vtbl;
    object->IMFMediaSourceTopologyProvider_iface.lpVtbl = &sequencer_topology_provider_vtbl;
    object->IMFMediaSource_iface.lpVtbl = &sequencer_source_vtbl;
    object->IMFGetService_iface.lpVtbl = &sequencer_get_service_vtbl;
    object->events_callback.lpVtbl = &sequencer_events_callback_vtbl;
    object->refcount = 1;
    list_init(&object->elements);
    InitializeCriticalSection(&object->cs);

    *source = &object->IMFSequencerSource_iface;

    return S_OK;
}

struct segment_offset
{
    IUnknown IUnknown_iface;
    LONG refcount;
    MFSequencerElementId id;
    MFTIME timeoffset;
};

static struct segment_offset *impl_offset_from_IUnknown(IUnknown *iface)
{
    return CONTAINING_RECORD(iface, struct segment_offset, IUnknown_iface);
}

static HRESULT WINAPI segment_offset_QueryInterface(IUnknown *iface, REFIID riid, void **obj)
{
    if (IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
        IUnknown_AddRef(iface);
        return S_OK;
    }

    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI segment_offset_AddRef(IUnknown *iface)
{
    struct segment_offset *offset = impl_offset_from_IUnknown(iface);
    return InterlockedIncrement(&offset->refcount);
}

static ULONG WINAPI segment_offset_Release(IUnknown *iface)
{
    struct segment_offset *offset = impl_offset_from_IUnknown(iface);
    ULONG refcount = InterlockedDecrement(&offset->refcount);

    if (!refcount)
        free(offset);

    return refcount;
}

static const IUnknownVtbl segment_offset_vtbl =
{
    segment_offset_QueryInterface,
    segment_offset_AddRef,
    segment_offset_Release,
};

BOOL sequencer_get_segment_offset(const PROPVARIANT *position, MFSequencerElementId *id, MFTIME *time)
{
    struct segment_offset *offset;

    if (!position || position->vt != VT_UNKNOWN || !position->punkVal
            || position->punkVal->lpVtbl != &segment_offset_vtbl)
        return FALSE;

    offset = impl_offset_from_IUnknown(position->punkVal);
    *id = offset->id;
    *time = offset->timeoffset;

    return TRUE;
}

/***********************************************************************
 *      MFCreateSequencerSegmentOffset (mf.@)
 */
HRESULT WINAPI MFCreateSequencerSegmentOffset(MFSequencerElementId id, MFTIME timeoffset, PROPVARIANT *ret)
{
    struct segment_offset *offset;

    TRACE("%#lx, %s, %p.\n", id, debugstr_time(timeoffset), ret);

    if (!ret)
        return E_POINTER;

    if (!(offset = calloc(1, sizeof(*offset))))
        return E_OUTOFMEMORY;

    offset->IUnknown_iface.lpVtbl = &segment_offset_vtbl;
    offset->refcount = 1;
    offset->id = id;
    offset->timeoffset = timeoffset;

    V_VT(ret) = VT_UNKNOWN;
    V_UNKNOWN(ret) = &offset->IUnknown_iface;

    return S_OK;
}
