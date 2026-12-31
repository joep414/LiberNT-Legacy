/*
 * Copyright 2012 Austin English
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdarg.h>
#include <stddef.h>
#include <stdbool.h>
#include <assert.h>

#define COBJMACROS
#include "windef.h"
#include "winbase.h"

#define EXTERN_GUID DEFINE_GUID
#include "initguid.h"
#include "strmif.h"
#include "wmvcore_private.h"

#include "wmsdk.h"
#ifdef __LIBERNT__
#include "wmsecure.h"
#endif
#include <float.h>

#include "wine/debug.h"
#include "wine/list.h"

WINE_DEFAULT_DEBUG_CHANNEL(wmvcore);

union async_op_data
{
    struct
    {
        QWORD start;
        QWORD duration;
        void *context;
        HRESULT hr;
    } start;
};

struct async_op
{
    enum async_op_type
    {
        ASYNC_OP_START,
        ASYNC_OP_STOP,
        ASYNC_OP_CLOSE,
    } type;
    union async_op_data u;
    struct list entry;
};

struct sample
{
    INSSBuffer *buffer;
    QWORD pts, duration;
    DWORD flags, output;
    WORD stream;
    BOOL read_compressed;
};

#define MAX_DELIVERY_OUTPUTS 64

/* A timer on the clock of the stream, reported as WMT_TIMER. */
struct stream_timer
{
    struct list entry;
    DWORD id;
    QWORD time;
    void *param;
};

/* A timer on the reference clock, which sets an event. */
struct advise
{
    struct list entry;
    HANDLE timer;
    HANDLE event;
    DWORD_PTR cookie;
    LONG fired;
};

enum network_flag
{
    NETWORK_FLAG_MULTICAST,
    NETWORK_FLAG_HTTP,
    NETWORK_FLAG_UDP,
    NETWORK_FLAG_TCP,
    NETWORK_FLAG_FAST_CACHE,
    NETWORK_FLAG_RESENDS,
    NETWORK_FLAG_THINNING,
    NETWORK_FLAG_RERUN_PROXY_DETECTION,
    NETWORK_FLAG_COUNT
};

struct proxy_config
{
    WMT_PROXY_SETTINGS settings;
    WCHAR *hostname;
    WCHAR *exceptions;
    DWORD port;
    BOOL bypass_for_local;
};

/* TODO: only local files can be opened, so these settings are stored but have no effect */
struct network_config
{
    QWORD buffering_time;
    QWORD accelerated_streaming_duration;
    BOOL flags[NETWORK_FLAG_COUNT];
    bool flags_set[NETWORK_FLAG_COUNT];
    BOOL content_caching;
    DWORD reconnect_limit;
    bool reconnect_limit_set;
    DWORD bandwidth;
    struct proxy_config proxies[2];
    WM_PORT_NUMBER_RANGE *port_ranges;
    DWORD port_range_count;
    WCHAR **logging_urls;
    DWORD logging_url_count;
};

struct queued_sample
{
    struct list entry;
    struct sample sample;
};

struct delivery_thread
{
    struct async_reader *reader;
    HANDLE thread;
    struct list samples;
    bool dedicated;
    BOOL just_in_time_decode;
    BOOL single_output_buffer;
    bool busy;
    bool exit;
};

#ifdef __LIBERNT__
/* Not documented. Media players ask every reader for it and hand over the object that wraps the reader,
 * which has a secure channel. */
DEFINE_GUID(IID_reader_owner, 0x7af7d5ed, 0x4ef9, 0x48da, 0xa4, 0xb6, 0x8e, 0xa7, 0xeb, 0x38, 0xf5, 0xcc);

struct reader_owner
{
    const struct reader_owner_vtbl *lpVtbl;
};

struct reader_owner_vtbl
{
    HRESULT (WINAPI *QueryInterface)(struct reader_owner *iface, REFIID iid, void **out);
    ULONG (WINAPI *AddRef)(struct reader_owner *iface);
    ULONG (WINAPI *Release)(struct reader_owner *iface);
    HRESULT (WINAPI *SetOwner)(struct reader_owner *iface, IUnknown *owner);
};
#endif

struct async_reader
{
    IWMReader IWMReader_iface;
    IWMReaderAdvanced6 IWMReaderAdvanced6_iface;
    IWMReaderAccelerator IWMReaderAccelerator_iface;
    IWMReaderNetworkConfig2 IWMReaderNetworkConfig2_iface;
    IWMReaderStreamClock IWMReaderStreamClock_iface;
    IWMReaderTypeNegotiation IWMReaderTypeNegotiation_iface;
    IReferenceClock IReferenceClock_iface;
#ifdef __LIBERNT__
    struct reader_owner reader_owner_iface;
#endif
    IUnknown *reader_inner;
    LONG refcount;

    IWMSyncReader2 *reader;

    CRITICAL_SECTION cs;

    IWMReaderCallbackAdvanced *callback_advanced;
    IWMReaderAllocatorEx *allocator;
    IWMReaderCallback *callback;
    void *context;

    REFERENCE_TIME clock_start;
    LARGE_INTEGER clock_frequency;

    HANDLE callback_thread;
    CRITICAL_SECTION callback_cs;
    CONDITION_VARIABLE callback_cv;

    bool running;
    struct list async_ops;

    CONDITION_VARIABLE delivery_cv;
    struct delivery_thread delivery[MAX_DELIVERY_OUTPUTS];

    HANDLE read_thread;
    CRITICAL_SECTION read_cs;
    CONDITION_VARIABLE read_cv;
    bool read_requested;
    bool read_done;
    bool read_exit;
    HRESULT read_hr;
    struct sample read_sample;

    bool user_clock;
    bool ontime_pending;
    QWORD user_time;

    bool started;
    bool paused;
    REFERENCE_TIME pause_time;
    QWORD position;
    unsigned int pending_errors;
    bool preroll_pending;

    REFERENCE_TIME stop_time;
    struct list timers;
    DWORD next_timer_id;
    struct list advises;
    DWORD_PTR next_advise_cookie;

    WCHAR *url;
    BOOL manual_stream_selection;
    BOOL receive_selection_callbacks;
    BOOL log_client_id;
    WMT_PLAY_MODE play_mode;
    struct network_config network;
};

struct allocator
{
    IWMReaderAllocatorEx IWMReaderAllocatorEx_iface;
    LONG refcount;

    IWMReaderCallbackAdvanced *callback;
};

static struct allocator *impl_from_IWMReaderAllocatorEx(IWMReaderAllocatorEx *iface)
{
    return CONTAINING_RECORD(iface, struct allocator, IWMReaderAllocatorEx_iface);
}

static HRESULT WINAPI allocator_QueryInterface(IWMReaderAllocatorEx *iface, REFIID iid, void **out)
{
    struct allocator *allocator = impl_from_IWMReaderAllocatorEx(iface);

    TRACE("iface %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (IsEqualIID(iid, &IID_IUnknown)
            || IsEqualIID(iid, &IID_IWMReaderAllocatorEx))
        *out = &allocator->IWMReaderAllocatorEx_iface;
    else
    {
        WARN("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
        return E_NOINTERFACE;
    }

    IUnknown_AddRef((IUnknown *)*out);
    return S_OK;
}

static ULONG WINAPI allocator_AddRef(IWMReaderAllocatorEx *iface)
{
    struct allocator *allocator = impl_from_IWMReaderAllocatorEx(iface);
    ULONG refcount = InterlockedIncrement(&allocator->refcount);
    TRACE("iface %p increasing refcount to %lu.\n", iface, refcount);
    return refcount;
}

static ULONG WINAPI allocator_Release(IWMReaderAllocatorEx *iface)
{
    struct allocator *allocator = impl_from_IWMReaderAllocatorEx(iface);
    ULONG refcount = InterlockedDecrement(&allocator->refcount);

    TRACE("iface %p decreasing refcount to %lu.\n", iface, refcount);

    if (!refcount)
    {
        if (allocator->callback)
            IWMReaderCallbackAdvanced_Release(allocator->callback);
        free(allocator);
    }

    return refcount;
}

static HRESULT WINAPI allocator_AllocateForStreamEx(IWMReaderAllocatorEx *iface,
        WORD stream_number, DWORD size, INSSBuffer **sample, DWORD flags,
        QWORD pts, QWORD duration, void *context)
{
    struct allocator *allocator = impl_from_IWMReaderAllocatorEx(iface);

    TRACE("iface %p, stream_number %u, size %#lx, sample %p, flags %#lx, pts %I64d, duration %I64d, context %p.\n",
            iface, stream_number, size, sample, flags, pts, duration, context);

    if (allocator->callback)
        return IWMReaderCallbackAdvanced_AllocateForStream(allocator->callback,
                stream_number, size, sample, context);

    return E_NOTIMPL;
}

static HRESULT WINAPI allocator_AllocateForOutputEx(IWMReaderAllocatorEx *iface,
        DWORD output, DWORD size, INSSBuffer **sample, DWORD flags,
        QWORD pts, QWORD duration, void *context)
{
    struct allocator *allocator = impl_from_IWMReaderAllocatorEx(iface);

    TRACE("iface %p, output %lu, size %#lx, sample %p, flags %#lx, pts %I64d, duration %I64d, context %p.\n",
            iface, output, size, sample, flags, pts, duration, context);

    if (allocator->callback)
        return IWMReaderCallbackAdvanced_AllocateForOutput(allocator->callback,
                output, size, sample, context);

    return E_NOTIMPL;
}

static const IWMReaderAllocatorExVtbl allocator_vtbl =
{
    allocator_QueryInterface,
    allocator_AddRef,
    allocator_Release,
    allocator_AllocateForStreamEx,
    allocator_AllocateForOutputEx,
};

static HRESULT allocator_create(IWMReaderCallback *callback, IWMReaderAllocatorEx **out)
{
    struct allocator *allocator;
    HRESULT hr;

    if (!(allocator = calloc(1, sizeof(*allocator))))
        return E_OUTOFMEMORY;
    allocator->IWMReaderAllocatorEx_iface.lpVtbl = &allocator_vtbl;
    allocator->refcount = 1;

    if (FAILED(hr = IWMReaderCallback_QueryInterface(callback,
            &IID_IWMReaderCallbackAdvanced, (void **)&allocator->callback)))
    {
        WARN("Failed to retrieve IWMReaderCallbackAdvanced interface, hr %#lx\n", hr);
        allocator->callback = NULL;
    }

    *out = &allocator->IWMReaderAllocatorEx_iface;
    return S_OK;
}

static REFERENCE_TIME get_current_time(const struct async_reader *reader)
{
    LARGE_INTEGER time;

    QueryPerformanceCounter(&time);
    return (time.QuadPart * 1000) / reader->clock_frequency.QuadPart * 10000;
}

static DWORD async_reader_get_wait_timeout(struct async_reader *reader, QWORD pts)
{
    REFERENCE_TIME current_time = reader->user_time;
    DWORD timeout = INFINITE;

    if (!reader->user_clock)
    {
        current_time = get_current_time(reader) - reader->clock_start;
        timeout = (pts - current_time) / 10000;
    }

    return pts > current_time ? timeout : 0;
}

/* The position of the clock of the stream. */
static QWORD async_reader_get_stream_time(struct async_reader *reader)
{
    if (!reader->started)
        return reader->stop_time;
    if (reader->user_clock)
        return reader->user_time;
    return (reader->paused ? reader->pause_time : get_current_time(reader)) - reader->clock_start;
}

/* Returns the time in milliseconds until the first timer expires. */
static DWORD async_reader_get_timer_timeout(struct async_reader *reader)
{
    struct stream_timer *timer;
    DWORD timeout = INFINITE;
    QWORD now;

    if (list_empty(&reader->timers) || !reader->started || reader->paused || reader->user_clock)
        return INFINITE;

    now = async_reader_get_stream_time(reader);
    LIST_FOR_EACH_ENTRY(timer, &reader->timers, struct stream_timer, entry)
    {
        if (timer->time <= now)
            return 0;
        timeout = min(timeout, min((timer->time - now + 9999) / 10000, INFINITE - 1));
    }
    return timeout;
}

/* Reports one expired timer. The lock is released during the callback. */
static bool async_reader_report_timer(struct async_reader *reader)
{
    struct stream_timer *timer, *first = NULL;
    QWORD now;

    if (list_empty(&reader->timers) || !reader->started || reader->paused)
        return false;

    now = async_reader_get_stream_time(reader);
    LIST_FOR_EACH_ENTRY(timer, &reader->timers, struct stream_timer, entry)
    {
        if (timer->time <= now && (!first || timer->time < first->time))
            first = timer;
    }
    if (!first)
        return false;

    list_remove(&first->entry);
    LeaveCriticalSection(&reader->callback_cs);
    IWMReaderCallback_OnStatus(reader->callback, WMT_TIMER, S_OK,
            WMT_TYPE_DWORD, (BYTE *)&first->id, first->param);
    free(first);
    EnterCriticalSection(&reader->callback_cs);
    return true;
}

static void async_reader_clear_timers(struct async_reader *reader)
{
    struct stream_timer *timer, *next;

    LIST_FOR_EACH_ENTRY_SAFE(timer, next, &reader->timers, struct stream_timer, entry)
    {
        list_remove(&timer->entry);
        free(timer);
    }
}

/* There is nothing to load in advance from a local file, so prerolling completes at once. */
static void async_reader_report_preroll(struct async_reader *reader)
{
    static const DWORD zero;

    if (!reader->preroll_pending)
        return;
    reader->preroll_pending = false;
    LeaveCriticalSection(&reader->callback_cs);
    IWMReaderCallback_OnStatus(reader->callback, WMT_PREROLL_READY, S_OK,
            WMT_TYPE_DWORD, (BYTE *)&zero, reader->context);
    IWMReaderCallback_OnStatus(reader->callback, WMT_PREROLL_COMPLETE, S_OK,
            WMT_TYPE_DWORD, (BYTE *)&zero, reader->context);
    EnterCriticalSection(&reader->callback_cs);
}

/* Requests which do not fit the current state succeed, and report the error to the callback. */
static void async_reader_report_errors(struct async_reader *reader)
{
    static const DWORD zero;

    while (reader->pending_errors)
    {
        --reader->pending_errors;
        LeaveCriticalSection(&reader->callback_cs);
        IWMReaderCallback_OnStatus(reader->callback, WMT_ERROR, E_UNEXPECTED,
                WMT_TYPE_DWORD, (BYTE *)&zero, reader->context);
        EnterCriticalSection(&reader->callback_cs);
    }
}

static void async_reader_resume(struct async_reader *reader)
{
    if (reader->paused)
        reader->clock_start += get_current_time(reader) - reader->pause_time;
    reader->paused = false;
}

static bool async_reader_delivery_pending(struct async_reader *reader)
{
    unsigned int i;

    for (i = 0; i < MAX_DELIVERY_OUTPUTS; ++i)
    {
        if (reader->delivery[i].busy || !list_empty(&reader->delivery[i].samples))
            return true;
    }
    return false;
}

static bool async_reader_wait_pts(struct async_reader *reader, QWORD pts)
{
    IWMReaderCallbackAdvanced *callback_advanced = reader->callback_advanced;
    DWORD timeout;

    TRACE("reader %p, pts %I64d.\n", reader, pts);

    while (reader->running && list_empty(&reader->async_ops))
    {
        if (reader->pending_errors)
        {
            async_reader_report_errors(reader);
            continue;
        }
        if (reader->paused)
        {
            SleepConditionVariableCS(&reader->callback_cv, &reader->callback_cs, INFINITE);
            continue;
        }
        if (async_reader_report_timer(reader))
            continue;
        if (reader->user_clock && reader->ontime_pending && pts > reader->user_time && callback_advanced)
        {
            QWORD user_time;

            if (async_reader_delivery_pending(reader))
            {
                SleepConditionVariableCS(&reader->delivery_cv, &reader->callback_cs, INFINITE);
                continue;
            }
            user_time = reader->user_time;
            reader->ontime_pending = false;
            LeaveCriticalSection(&reader->callback_cs);
            IWMReaderCallbackAdvanced_OnTime(callback_advanced, user_time, reader->context);
            EnterCriticalSection(&reader->callback_cs);
            continue;
        }
        if (!(timeout = async_reader_get_wait_timeout(reader, pts)))
            return true;
        timeout = min(timeout, async_reader_get_timer_timeout(reader));
        SleepConditionVariableCS(&reader->callback_cv, &reader->callback_cs, timeout);
    }

    return false;
}

static void async_reader_deliver_sample(struct async_reader *reader, struct sample *sample)
{
    IWMReaderCallbackAdvanced *callback_advanced = reader->callback_advanced;
    IWMReaderCallback *callback = reader->callback;
    HRESULT hr;

    TRACE("reader %p, output %lu, stream %u, pts %s, duration %s, flags %#lx, buffer %p.\n",
            reader, sample->output, sample->stream, debugstr_time(sample->pts),
            debugstr_time(sample->duration), sample->flags, sample->buffer);

    LeaveCriticalSection(&reader->callback_cs);
    if (sample->read_compressed)
        hr = IWMReaderCallbackAdvanced_OnStreamSample(callback_advanced, sample->stream,
                sample->pts, sample->duration, sample->flags, sample->buffer, reader->context);
    else
        hr = IWMReaderCallback_OnSample(callback, sample->output, sample->pts, sample->duration,
                sample->flags, sample->buffer, reader->context);
    EnterCriticalSection(&reader->callback_cs);

    TRACE("Callback returned %#lx.\n", hr);

    INSSBuffer_Release(sample->buffer);
}

static DWORD WINAPI async_reader_delivery_thread(void *arg)
{
    struct delivery_thread *thread = arg;
    struct async_reader *reader = thread->reader;
    struct queued_sample *queued;
    struct list *entry;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);

    EnterCriticalSection(&reader->callback_cs);
    for (;;)
    {
        while (list_empty(&thread->samples) && !thread->exit)
            SleepConditionVariableCS(&reader->delivery_cv, &reader->callback_cs, INFINITE);
        if (!(entry = list_head(&thread->samples)))
            break;

        queued = LIST_ENTRY(entry, struct queued_sample, entry);
        list_remove(&queued->entry);
        assert(!thread->busy);
        thread->busy = true;
        async_reader_deliver_sample(reader, &queued->sample);
        assert(thread->busy);
        thread->busy = false;
        free(queued);
        WakeAllConditionVariable(&reader->delivery_cv);
    }
    LeaveCriticalSection(&reader->callback_cs);

    CoUninitialize();
    return 0;
}

static bool async_reader_queue_sample(struct async_reader *reader, struct sample *sample)
{
    struct delivery_thread *thread;
    struct queued_sample *queued;

    if (sample->output >= MAX_DELIVERY_OUTPUTS)
        return false;
    thread = &reader->delivery[sample->output];
    if (!thread->dedicated && list_empty(&thread->samples) && !thread->busy)
        return false;

    if (!(queued = malloc(sizeof(*queued))))
        return false;
    if (!thread->thread)
    {
        thread->reader = reader;
        thread->exit = false;
        if (!(thread->thread = CreateThread(NULL, 0, async_reader_delivery_thread, thread, 0, NULL)))
        {
            ERR("Failed to create delivery thread, error %lu.\n", GetLastError());
            free(queued);
            return false;
        }
    }

    queued->sample = *sample;
    list_add_tail(&thread->samples, &queued->entry);
    WakeAllConditionVariable(&reader->delivery_cv);
    return true;
}

static void async_reader_flush_delivery(struct async_reader *reader, bool discard)
{
    struct queued_sample *queued, *next;
    unsigned int i;

    for (i = 0; discard && i < MAX_DELIVERY_OUTPUTS; ++i)
    {
        LIST_FOR_EACH_ENTRY_SAFE(queued, next, &reader->delivery[i].samples, struct queued_sample, entry)
        {
            list_remove(&queued->entry);
            INSSBuffer_Release(queued->sample.buffer);
            free(queued);
        }
    }

    while (async_reader_delivery_pending(reader))
        SleepConditionVariableCS(&reader->delivery_cv, &reader->callback_cs, INFINITE);
}

static void async_reader_stop_delivery_threads(struct async_reader *reader)
{
    unsigned int i;

    EnterCriticalSection(&reader->callback_cs);
    for (i = 0; i < MAX_DELIVERY_OUTPUTS; ++i)
        reader->delivery[i].exit = true;
    LeaveCriticalSection(&reader->callback_cs);
    WakeAllConditionVariable(&reader->delivery_cv);

    for (i = 0; i < MAX_DELIVERY_OUTPUTS; ++i)
    {
        struct delivery_thread *thread = &reader->delivery[i];

        thread->just_in_time_decode = FALSE;
        thread->single_output_buffer = FALSE;
        if (!thread->thread)
            continue;
        WaitForSingleObject(thread->thread, INFINITE);
        CloseHandle(thread->thread);
        thread->thread = NULL;
        assert(list_empty(&thread->samples));
        assert(!thread->busy);
    }
}

static DWORD WINAPI async_reader_read_thread(void *arg)
{
    struct async_reader *reader = arg;
    struct sample sample;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);

    EnterCriticalSection(&reader->callback_cs);
    for (;;)
    {
        while (!reader->read_requested && !reader->read_exit)
            SleepConditionVariableCS(&reader->read_cv, &reader->callback_cs, INFINITE);
        if (!reader->read_requested)
            break;
        assert(!reader->read_done);
        reader->read_requested = false;
        LeaveCriticalSection(&reader->callback_cs);

        EnterCriticalSection(&reader->read_cs);
        hr = IWMSyncReader2_GetNextSample(reader->reader, 0, &sample.buffer, &sample.pts,
                &sample.duration, &sample.flags, &sample.output, &sample.stream);
        if (hr == S_OK && FAILED(IWMSyncReader2_GetReadStreamSamples(reader->reader, sample.stream,
                &sample.read_compressed)))
            sample.read_compressed = FALSE;
        LeaveCriticalSection(&reader->read_cs);

        EnterCriticalSection(&reader->callback_cs);
        reader->read_hr = hr;
        reader->read_sample = sample;
        reader->read_done = true;
        WakeAllConditionVariable(&reader->read_cv);
    }
    LeaveCriticalSection(&reader->callback_cs);

    CoUninitialize();
    return 0;
}

static HRESULT async_reader_read_sample(struct async_reader *reader, struct sample *sample)
{
    if (!reader->read_thread)
    {
        reader->read_exit = false;
        if (!(reader->read_thread = CreateThread(NULL, 0, async_reader_read_thread, reader, 0, NULL)))
        {
            ERR("Failed to create the reading thread, error %lu.\n", GetLastError());
            return E_OUTOFMEMORY;
        }
    }

    assert(!reader->read_requested);
    assert(!reader->read_done);
    reader->read_requested = true;
    WakeAllConditionVariable(&reader->read_cv);
    while (!reader->read_done)
        SleepConditionVariableCS(&reader->read_cv, &reader->callback_cs, INFINITE);
    reader->read_done = false;
    *sample = reader->read_sample;
    return reader->read_hr;
}

static void async_reader_stop_read_thread(struct async_reader *reader)
{
    if (!reader->read_thread)
        return;

    EnterCriticalSection(&reader->callback_cs);
    reader->read_exit = true;
    LeaveCriticalSection(&reader->callback_cs);
    WakeAllConditionVariable(&reader->read_cv);

    WaitForSingleObject(reader->read_thread, INFINITE);
    CloseHandle(reader->read_thread);
    reader->read_thread = NULL;
    assert(!reader->read_requested);
    assert(!reader->read_done);
}

static void callback_thread_run(struct async_reader *reader)
{
    IWMReaderCallbackAdvanced *callback_advanced = reader->callback_advanced;
    IWMReaderCallback *callback = reader->callback;
    static const DWORD zero;
    HRESULT hr = S_OK;

    while (reader->running && list_empty(&reader->async_ops))
    {
        struct sample sample;

        hr = async_reader_read_sample(reader, &sample);
        if (hr != S_OK)
            break;

        if (!async_reader_wait_pts(reader, sample.pts))
        {
            INSSBuffer_Release(sample.buffer);
            continue;
        }
        reader->position = sample.pts + sample.duration;
        if (!async_reader_queue_sample(reader, &sample))
            async_reader_deliver_sample(reader, &sample);
    }

    async_reader_flush_delivery(reader, hr != NS_E_NO_MORE_SAMPLES);

    if (hr == NS_E_NO_MORE_SAMPLES)
    {
        LeaveCriticalSection(&reader->callback_cs);

        IWMReaderCallback_OnStatus(callback, WMT_END_OF_STREAMING, S_OK,
                WMT_TYPE_DWORD, (BYTE *)&zero, reader->context);
        IWMReaderCallback_OnStatus(callback, WMT_EOF, S_OK,
                WMT_TYPE_DWORD, (BYTE *)&zero, reader->context);

        EnterCriticalSection(&reader->callback_cs);

        while (reader->user_clock && callback_advanced && reader->running && list_empty(&reader->async_ops))
        {
            QWORD user_time = reader->user_time;

            if (async_reader_report_timer(reader))
                continue;
            if (!reader->ontime_pending)
            {
                SleepConditionVariableCS(&reader->callback_cv, &reader->callback_cs, INFINITE);
                continue;
            }
            reader->ontime_pending = false;
            LeaveCriticalSection(&reader->callback_cs);
            IWMReaderCallbackAdvanced_OnTime(callback_advanced, user_time, reader->context);
            EnterCriticalSection(&reader->callback_cs);
        }

        TRACE("Reached end of stream; exiting.\n");
    }
    else if (hr != S_OK)
    {
        ERR("Failed to get sample, hr %#lx.\n", hr);
    }
}

static DWORD WINAPI async_reader_callback_thread(void *arg)
{
    struct async_reader *reader = arg;
    static const DWORD zero;
    struct list *entry;
    HRESULT hr = S_OK;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);

    IWMReaderCallback_OnStatus(reader->callback, WMT_OPENED, S_OK,
            WMT_TYPE_DWORD, (BYTE *)&zero, reader->context);

    EnterCriticalSection(&reader->callback_cs);

    while (reader->running)
    {
        async_reader_report_errors(reader);
        async_reader_report_preroll(reader);

        if ((entry = list_head(&reader->async_ops)))
        {
            struct async_op *op = LIST_ENTRY(entry, struct async_op, entry);
            list_remove(&op->entry);

            hr = list_empty(&reader->async_ops) ? S_OK : E_ABORT;
            switch (op->type)
            {
                case ASYNC_OP_START:
                {
                    if (SUCCEEDED(hr))
                        hr = op->u.start.hr;
                    if (hr != NS_E_INVALID_REQUEST)
                        reader->context = op->u.start.context;
                    reader->user_time = 0;
                    async_reader_clear_timers(reader);
                    if (op->u.start.start == WM_START_CURRENTPOSITION)
                        op->u.start.start = reader->position;
                    if (SUCCEEDED(hr))
                        hr = IWMSyncReader2_SetRange(reader->reader, op->u.start.start, op->u.start.duration);
                    if (SUCCEEDED(hr))
                    {
                        reader->clock_start = get_current_time(reader) - op->u.start.start;
                        reader->position = op->u.start.start;
                    }

                    LeaveCriticalSection(&reader->callback_cs);
                    IWMReaderCallback_OnStatus(reader->callback, WMT_STARTED, hr,
                            WMT_TYPE_DWORD, (BYTE *)&zero, reader->context);
                    EnterCriticalSection(&reader->callback_cs);

                    if (SUCCEEDED(hr))
                        callback_thread_run(reader);
                    break;
                }

                case ASYNC_OP_STOP:
                    LeaveCriticalSection(&reader->callback_cs);
                    IWMReaderCallback_OnStatus(reader->callback, WMT_STOPPED, hr,
                            WMT_TYPE_DWORD, (BYTE *)&zero, reader->context);
                    EnterCriticalSection(&reader->callback_cs);
                    break;

                case ASYNC_OP_CLOSE:
                    LeaveCriticalSection(&reader->callback_cs);
                    IWMReaderCallback_OnStatus(reader->callback, WMT_CLOSED, hr,
                            WMT_TYPE_DWORD, (BYTE *)&zero, reader->context);
                    EnterCriticalSection(&reader->callback_cs);

                    if (SUCCEEDED(hr))
                        reader->running = false;
                    break;
            }

            free(op);
        }

        if (reader->running && list_empty(&reader->async_ops) && async_reader_report_timer(reader))
            continue;
        if (reader->running && list_empty(&reader->async_ops) && !reader->pending_errors && !reader->preroll_pending)
            SleepConditionVariableCS(&reader->callback_cv, &reader->callback_cs, async_reader_get_timer_timeout(reader));
    }

    LeaveCriticalSection(&reader->callback_cs);

    CoUninitialize();
    TRACE("Reader is stopping; exiting.\n");
    return 0;
}

static void async_reader_close(struct async_reader *reader)
{
    struct async_op *op, *next;
    IWMReaderCallback *callback;

    if (reader->callback_thread)
    {
        WaitForSingleObject(reader->callback_thread, INFINITE);
        CloseHandle(reader->callback_thread);
        reader->callback_thread = NULL;
    }
    async_reader_stop_delivery_threads(reader);
    async_reader_stop_read_thread(reader);

    LIST_FOR_EACH_ENTRY_SAFE(op, next, &reader->async_ops, struct async_op, entry)
    {
        list_remove(&op->entry);
        free(op);
    }

    if (reader->allocator)
        IWMReaderAllocatorEx_Release(reader->allocator);
    reader->allocator = NULL;

    if (reader->callback_advanced)
        IWMReaderCallbackAdvanced_Release(reader->callback_advanced);
    reader->callback_advanced = NULL;

    EnterCriticalSection(&reader->callback_cs);
    callback = reader->callback;
    reader->callback = NULL;
    reader->context = NULL;
    free(reader->url);
    reader->url = NULL;
    reader->started = false;
    reader->paused = false;
    reader->position = 0;
    reader->pending_errors = 0;
    reader->preroll_pending = false;
    reader->stop_time = 0;
    async_reader_clear_timers(reader);
    reader->user_clock = false;
    reader->manual_stream_selection = FALSE;
    LeaveCriticalSection(&reader->callback_cs);

    if (callback)
        IWMReaderCallback_Release(callback);
}

static HRESULT async_reader_open(struct async_reader *reader, IWMReaderCallback *callback, void *context)
{
    HRESULT hr = E_OUTOFMEMORY;

    reader->callback = callback;
    IWMReaderCallback_AddRef(reader->callback);
    reader->context = context;

    if (FAILED(hr = allocator_create(reader->callback, &reader->allocator)))
        goto error;

    if (FAILED(hr = IWMReaderCallback_QueryInterface(callback, &IID_IWMReaderCallbackAdvanced,
            (void **)&reader->callback_advanced)))
    {
        WARN("Failed to retrieve IWMReaderCallbackAdvanced interface, hr %#lx\n", hr);
        reader->callback_advanced = NULL;
    }

    reader->running = true;
    if (!(reader->callback_thread = CreateThread(NULL, 0, async_reader_callback_thread, reader, 0, NULL)))
        goto error;

    return S_OK;

error:
    async_reader_close(reader);
    return hr;
}

static HRESULT async_reader_queue_op(struct async_reader *reader, enum async_op_type type, union async_op_data *data)
{
    struct async_op *op;

    if (!(op = calloc(1, sizeof(*op))))
        return E_OUTOFMEMORY;
    op->type = type;
    if (data)
        op->u = *data;

    EnterCriticalSection(&reader->callback_cs);
    if (reader->started)
        reader->stop_time = async_reader_get_stream_time(reader);
    reader->started = type == ASYNC_OP_START && SUCCEEDED(op->u.start.hr);
    reader->paused = false;
    list_add_tail(&reader->async_ops, &op->entry);
    LeaveCriticalSection(&reader->callback_cs);
    WakeConditionVariable(&reader->callback_cv);

    return S_OK;
}

/* Frees the timers of the reference clock, all or only those which expired. */
static void async_reader_clear_advises(struct async_reader *reader, bool only_fired)
{
    struct advise *advise, *next;

    LIST_FOR_EACH_ENTRY_SAFE(advise, next, &reader->advises, struct advise, entry)
    {
        if (only_fired && !InterlockedCompareExchange(&advise->fired, 0, 0))
            continue;
        list_remove(&advise->entry);
        DeleteTimerQueueTimer(NULL, advise->timer, INVALID_HANDLE_VALUE);
        free(advise);
    }
}

static void network_config_reset_logging_urls(struct network_config *config)
{
    DWORD i;

    for (i = 0; i < config->logging_url_count; ++i)
        free(config->logging_urls[i]);
    free(config->logging_urls);
    config->logging_urls = NULL;
    config->logging_url_count = 0;
}

static void network_config_init(struct network_config *config)
{
    unsigned int i;

    config->buffering_time = 50000000;
    config->accelerated_streaming_duration = 100000000;
    config->content_caching = TRUE;
    config->reconnect_limit = 25;
    for (i = 0; i < NETWORK_FLAG_COUNT; ++i)
        config->flags[i] = i != NETWORK_FLAG_RERUN_PROXY_DETECTION;
    config->proxies[0].settings = WMT_PROXY_SETTING_BROWSER;
    config->proxies[0].port = 80;
    config->proxies[1].settings = WMT_PROXY_SETTING_NONE;
    config->proxies[1].port = 554;
}

static void network_config_cleanup(struct network_config *config)
{
    unsigned int i;

    network_config_reset_logging_urls(config);
    free(config->port_ranges);
    for (i = 0; i < ARRAYSIZE(config->proxies); ++i)
    {
        free(config->proxies[i].hostname);
        free(config->proxies[i].exceptions);
    }
}

static struct async_reader *impl_from_IWMReader(IWMReader *iface)
{
    return CONTAINING_RECORD(iface, struct async_reader, IWMReader_iface);
}

static HRESULT WINAPI WMReader_QueryInterface(IWMReader *iface, REFIID iid, void **out)
{
    struct async_reader *reader = impl_from_IWMReader(iface);

    TRACE("reader %p, iid %s, out %p.\n", reader, debugstr_guid(iid), out);

    if (IsEqualIID(iid, &IID_IUnknown)
            || IsEqualIID(iid, &IID_IWMReader))
        *out = &reader->IWMReader_iface;
    else if (IsEqualIID(iid, &IID_IWMReaderAccelerator))
        *out = &reader->IWMReaderAccelerator_iface;
    else if (IsEqualIID(iid, &IID_IWMReaderAdvanced)
            || IsEqualIID(iid, &IID_IWMReaderAdvanced2)
            || IsEqualIID(iid, &IID_IWMReaderAdvanced3)
            || IsEqualIID(iid, &IID_IWMReaderAdvanced4)
            || IsEqualIID(iid, &IID_IWMReaderAdvanced5)
            || IsEqualIID(iid, &IID_IWMReaderAdvanced6))
        *out = &reader->IWMReaderAdvanced6_iface;
    else if (IsEqualIID(iid, &IID_IWMReaderNetworkConfig)
            || IsEqualIID(iid, &IID_IWMReaderNetworkConfig2))
        *out = &reader->IWMReaderNetworkConfig2_iface;
    else if (IsEqualIID(iid, &IID_IWMReaderStreamClock))
        *out = &reader->IWMReaderStreamClock_iface;
    else if (IsEqualIID(iid, &IID_IWMReaderTypeNegotiation))
        *out = &reader->IWMReaderTypeNegotiation_iface;
    else if (IsEqualIID(iid, &IID_IWMHeaderInfo)
            || IsEqualIID(iid, &IID_IWMHeaderInfo2)
            || IsEqualIID(iid, &IID_IWMHeaderInfo3)
            || IsEqualIID(iid, &IID_IWMLanguageList)
            || IsEqualIID(iid, &IID_IWMPacketSize)
            || IsEqualIID(iid, &IID_IWMPacketSize2)
            || IsEqualIID(iid, &IID_IWMProfile)
            || IsEqualIID(iid, &IID_IWMProfile2)
            || IsEqualIID(iid, &IID_IWMProfile3)
            || IsEqualIID(iid, &IID_IWMReaderPlaylistBurn)
            || IsEqualIID(iid, &IID_IWMReaderTimecode))
        return IUnknown_QueryInterface(reader->reader_inner, iid, out);
    else if (IsEqualIID(iid, &IID_IReferenceClock))
        *out = &reader->IReferenceClock_iface;
#ifdef __LIBERNT__
    else if (IsEqualIID(iid, &IID_reader_owner))
        *out = &reader->reader_owner_iface;
#endif
    else
    {
        FIXME("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
        *out = NULL;
        return E_NOINTERFACE;
    }

    IUnknown_AddRef((IUnknown *)*out);
    return S_OK;
}

static ULONG WINAPI WMReader_AddRef(IWMReader *iface)
{
    struct async_reader *reader = impl_from_IWMReader(iface);
    ULONG refcount = InterlockedIncrement(&reader->refcount);
    TRACE("%p increasing refcount to %lu.\n", reader, refcount);
    return refcount;
}

static ULONG WINAPI WMReader_Release(IWMReader *iface)
{
    struct async_reader *reader = impl_from_IWMReader(iface);
    ULONG refcount = InterlockedDecrement(&reader->refcount);

    TRACE("%p decreasing refcount to %lu.\n", reader, refcount);

    if (!refcount)
    {
        EnterCriticalSection(&reader->callback_cs);
        reader->running = false;
        LeaveCriticalSection(&reader->callback_cs);
        WakeConditionVariable(&reader->callback_cv);

        async_reader_close(reader);
        async_reader_clear_advises(reader, false);
        network_config_cleanup(&reader->network);

        reader->callback_cs.DebugInfo->Spare[0] = 0;
        DeleteCriticalSection(&reader->callback_cs);
        reader->read_cs.DebugInfo->Spare[0] = 0;
        DeleteCriticalSection(&reader->read_cs);
        reader->cs.DebugInfo->Spare[0] = 0;
        DeleteCriticalSection(&reader->cs);

        IWMSyncReader2_Close(reader->reader);

        IUnknown_Release(reader->reader_inner);
        free(reader);
    }

    return refcount;
}

static HRESULT WINAPI WMReader_Open(IWMReader *iface, const WCHAR *url,
        IWMReaderCallback *callback, void *context)
{
    struct async_reader *reader = impl_from_IWMReader(iface);
    HRESULT hr;

    TRACE("reader %p, url %s, callback %p, context %p.\n",
            reader, debugstr_w(url), callback, context);

    EnterCriticalSection(&reader->cs);

    if (SUCCEEDED(hr = IWMSyncReader2_Open(reader->reader, url)))
    {
        if (FAILED(hr = async_reader_open(reader, callback, context)))
        {
            IWMSyncReader2_Close(reader->reader);
        }
        else
        {
            EnterCriticalSection(&reader->callback_cs);
            reader->url = wcsdup(url);
            LeaveCriticalSection(&reader->callback_cs);
        }
    }

    LeaveCriticalSection(&reader->cs);
    return hr;
}

static HRESULT WINAPI WMReader_Close(IWMReader *iface)
{
    struct async_reader *reader = impl_from_IWMReader(iface);
    HRESULT hr;

    TRACE("reader %p.\n", reader);

    EnterCriticalSection(&reader->cs);

    if (SUCCEEDED(hr = async_reader_queue_op(reader, ASYNC_OP_CLOSE, NULL)))
    {
        async_reader_close(reader);
        hr = IWMSyncReader2_Close(reader->reader);
    }

    LeaveCriticalSection(&reader->cs);

    return hr;
}

static HRESULT WINAPI WMReader_GetOutputCount(IWMReader *iface, DWORD *count)
{
    struct async_reader *reader = impl_from_IWMReader(iface);

    TRACE("reader %p, count %p.\n", reader, count);

    return IWMSyncReader2_GetOutputCount(reader->reader, count);
}

static HRESULT WINAPI WMReader_GetOutputProps(IWMReader *iface, DWORD output, IWMOutputMediaProps **props)
{
    struct async_reader *reader = impl_from_IWMReader(iface);

    TRACE("reader %p, output %lu, props %p.\n", reader, output, props);

    return IWMSyncReader2_GetOutputProps(reader->reader, output, props);
}

static bool async_reader_is_video_props(IWMOutputMediaProps *props)
{
    GUID majortype;

    return SUCCEEDED(IWMOutputMediaProps_GetType(props, &majortype))
            && IsEqualGUID(&majortype, &WMMEDIATYPE_Video);
}

static HRESULT WINAPI WMReader_SetOutputProps(IWMReader *iface, DWORD output, IWMOutputMediaProps *props)
{
    struct async_reader *reader = impl_from_IWMReader(iface);
    IWMOutputMediaProps *current;
    HRESULT hr;

    TRACE("reader %p, output %lu, props %p.\n", reader, output, props);

    if (props && async_reader_is_video_props(props)
            && SUCCEEDED(IWMSyncReader2_GetOutputProps(reader->reader, output, &current)))
    {
        bool video = async_reader_is_video_props(current);

        IWMOutputMediaProps_Release(current);
        if (!video)
            return NS_E_INVALID_REQUEST;
    }

    EnterCriticalSection(&reader->read_cs);
    hr = IWMSyncReader2_SetOutputProps(reader->reader, output, props);
    LeaveCriticalSection(&reader->read_cs);
    return hr;
}

static HRESULT WINAPI WMReader_GetOutputFormatCount(IWMReader *iface, DWORD output, DWORD *count)
{
    struct async_reader *reader = impl_from_IWMReader(iface);

    TRACE("reader %p, output %lu, count %p.\n", reader, output, count);

    return IWMSyncReader2_GetOutputFormatCount(reader->reader, output, count);
}

static HRESULT WINAPI WMReader_GetOutputFormat(IWMReader *iface, DWORD output,
        DWORD index, IWMOutputMediaProps **props)
{
    struct async_reader *reader = impl_from_IWMReader(iface);

    TRACE("reader %p, output %lu, index %lu, props %p.\n", reader, output, index, props);

    return IWMSyncReader2_GetOutputFormat(reader->reader, output, index, props);
}

static HRESULT WINAPI WMReader_Start(IWMReader *iface,
        QWORD start, QWORD duration, float rate, void *context)
{
    union async_op_data data = {.start = {.start = start, .duration = duration, .context = context}};
    struct async_reader *reader = impl_from_IWMReader(iface);
    HRESULT hr;

    TRACE("reader %p, start %s, duration %s, rate %.8e, context %p.\n",
            reader, debugstr_time(start), debugstr_time(duration), rate, context);

    if (rate != 1.0f)
        FIXME("Ignoring rate %.8e.\n", rate);

    EnterCriticalSection(&reader->cs);

    if (!reader->callback_thread)
    {
        hr = NS_E_INVALID_REQUEST;
    }
    else
    {
        bool resumed;

        EnterCriticalSection(&reader->callback_cs);
        if ((resumed = reader->paused && start == WM_START_CURRENTPOSITION))
        {
            reader->context = context;
            async_reader_resume(reader);
        }
        else if (!reader->started && start == WM_START_CURRENTPOSITION)
        {
            data.start.hr = NS_E_INVALID_REQUEST;
        }
        LeaveCriticalSection(&reader->callback_cs);
        WakeConditionVariable(&reader->callback_cv);

        hr = resumed ? S_OK : async_reader_queue_op(reader, ASYNC_OP_START, &data);
    }

    LeaveCriticalSection(&reader->cs);

    return hr;
}

static HRESULT WINAPI WMReader_Stop(IWMReader *iface)
{
    struct async_reader *reader = impl_from_IWMReader(iface);
    HRESULT hr;

    TRACE("reader %p.\n", reader);

    EnterCriticalSection(&reader->cs);

    if (!reader->callback_thread)
        hr = E_UNEXPECTED;
    else
        hr = async_reader_queue_op(reader, ASYNC_OP_STOP, NULL);

    LeaveCriticalSection(&reader->cs);

    return hr;
}

static HRESULT WINAPI WMReader_Pause(IWMReader *iface)
{
    struct async_reader *reader = impl_from_IWMReader(iface);
    HRESULT hr = S_OK;

    TRACE("reader %p.\n", reader);

    EnterCriticalSection(&reader->callback_cs);

    if (!reader->callback)
    {
        hr = E_UNEXPECTED;
    }
    else if (!reader->started)
    {
        ++reader->pending_errors;
    }
    else if (!reader->paused)
    {
        reader->paused = true;
        reader->pause_time = get_current_time(reader);
    }

    LeaveCriticalSection(&reader->callback_cs);
    WakeConditionVariable(&reader->callback_cv);
    return hr;
}

static HRESULT WINAPI WMReader_Resume(IWMReader *iface)
{
    struct async_reader *reader = impl_from_IWMReader(iface);
    HRESULT hr = S_OK;

    TRACE("reader %p.\n", reader);

    EnterCriticalSection(&reader->callback_cs);

    if (!reader->callback)
        hr = E_UNEXPECTED;
    else if (!reader->paused)
        ++reader->pending_errors;
    else
        async_reader_resume(reader);

    LeaveCriticalSection(&reader->callback_cs);
    WakeConditionVariable(&reader->callback_cv);
    return hr;
}

static const IWMReaderVtbl WMReaderVtbl = {
    WMReader_QueryInterface,
    WMReader_AddRef,
    WMReader_Release,
    WMReader_Open,
    WMReader_Close,
    WMReader_GetOutputCount,
    WMReader_GetOutputProps,
    WMReader_SetOutputProps,
    WMReader_GetOutputFormatCount,
    WMReader_GetOutputFormat,
    WMReader_Start,
    WMReader_Stop,
    WMReader_Pause,
    WMReader_Resume
};

static struct async_reader *impl_from_IWMReaderAdvanced6(IWMReaderAdvanced6 *iface)
{
    return CONTAINING_RECORD(iface, struct async_reader, IWMReaderAdvanced6_iface);
}

static HRESULT WINAPI WMReaderAdvanced_QueryInterface(IWMReaderAdvanced6 *iface, REFIID iid, void **out)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    return IWMReader_QueryInterface(&reader->IWMReader_iface, iid, out);
}

static ULONG WINAPI WMReaderAdvanced_AddRef(IWMReaderAdvanced6 *iface)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    return IWMReader_AddRef(&reader->IWMReader_iface);
}

static ULONG WINAPI WMReaderAdvanced_Release(IWMReaderAdvanced6 *iface)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    return IWMReader_Release(&reader->IWMReader_iface);
}

static bool async_reader_is_open(struct async_reader *reader)
{
    bool open;

    EnterCriticalSection(&reader->callback_cs);
    open = !!reader->callback;
    LeaveCriticalSection(&reader->callback_cs);
    return open;
}

static HRESULT copy_string(const WCHAR *string, WCHAR *buffer, DWORD *len)
{
    DWORD size = wcslen(string) + 1, capacity = *len;

    *len = size;
    if (!buffer)
        return S_OK;
    if (capacity < size)
        return ASF_E_BUFFERTOOSMALL;
    memcpy(buffer, string, size * sizeof(WCHAR));
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced_SetUserProvidedClock(IWMReaderAdvanced6 *iface, BOOL user_clock)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, user_clock %d.\n", reader, user_clock);

    if (!async_reader_is_open(reader))
        return NS_E_INVALID_REQUEST;

    EnterCriticalSection(&reader->callback_cs);
    reader->user_clock = !!user_clock;
    LeaveCriticalSection(&reader->callback_cs);
    WakeConditionVariable(&reader->callback_cv);
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced_GetUserProvidedClock(IWMReaderAdvanced6 *iface, BOOL *user_clock)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, user_clock %p.\n", reader, user_clock);

    if (!user_clock)
        return E_POINTER;
    if (!async_reader_is_open(reader))
        return NS_E_INVALID_REQUEST;
    *user_clock = reader->user_clock;
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced_DeliverTime(IWMReaderAdvanced6 *iface, QWORD time)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, time %s.\n", reader, debugstr_time(time));

    EnterCriticalSection(&reader->callback_cs);

    if (!reader->user_clock)
    {
        LeaveCriticalSection(&reader->callback_cs);
        WARN("Not using a user-provided clock; returning E_UNEXPECTED.\n");
        return E_UNEXPECTED;
    }

    /* Players pass the highest time to get all samples at once */
    if (time > ~(QWORD)0 - 9999)
        reader->user_time = time;
    else
        reader->user_time = (time + 9999) / 10000 * 10000;
    reader->ontime_pending = true;

    LeaveCriticalSection(&reader->callback_cs);
    WakeConditionVariable(&reader->callback_cv);
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced_SetManualStreamSelection(IWMReaderAdvanced6 *iface, BOOL selection)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, selection %d.\n", reader, selection);

    if (!async_reader_is_open(reader))
        return NS_E_INVALID_REQUEST;
    reader->manual_stream_selection = selection;
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced_GetManualStreamSelection(IWMReaderAdvanced6 *iface, BOOL *selection)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, selection %p.\n", reader, selection);

    if (!selection)
        return E_POINTER;
    if (!async_reader_is_open(reader))
        return NS_E_INVALID_REQUEST;
    *selection = reader->manual_stream_selection;
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced_SetStreamsSelected(IWMReaderAdvanced6 *iface,
        WORD count, WORD *stream_numbers, WMT_STREAM_SELECTION *selections)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, count %u, stream_numbers %p, selections %p.\n",
            reader, count, stream_numbers, selections);

    return IWMSyncReader2_SetStreamsSelected(reader->reader, count, stream_numbers, selections);
}

static HRESULT WINAPI WMReaderAdvanced_GetStreamSelected(IWMReaderAdvanced6 *iface,
        WORD stream_number, WMT_STREAM_SELECTION *selection)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, stream_number %u, selection %p.\n", reader, stream_number, selection);

    return IWMSyncReader2_GetStreamSelected(reader->reader, stream_number, selection);
}

static HRESULT WINAPI WMReaderAdvanced_SetReceiveSelectionCallbacks(IWMReaderAdvanced6 *iface, BOOL get_callbacks)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, get_callbacks %d.\n", reader, get_callbacks);

    reader->receive_selection_callbacks = get_callbacks;
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced_GetReceiveSelectionCallbacks(IWMReaderAdvanced6 *iface, BOOL *get_callbacks)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, get_callbacks %p.\n", reader, get_callbacks);

    if (!get_callbacks)
        return E_POINTER;
    *get_callbacks = reader->receive_selection_callbacks;
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced_SetReceiveStreamSamples(IWMReaderAdvanced6 *iface,
        WORD stream_number, BOOL compressed)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    HRESULT hr;

    TRACE("reader %p, stream_number %u, compressed %d.\n", reader, stream_number, compressed);

    EnterCriticalSection(&reader->read_cs);
    hr = IWMSyncReader2_SetReadStreamSamples(reader->reader, stream_number, compressed);
    LeaveCriticalSection(&reader->read_cs);
    return hr;
}

static HRESULT WINAPI WMReaderAdvanced_GetReceiveStreamSamples(IWMReaderAdvanced6 *iface, WORD stream_num,
        BOOL *receive_stream_samples)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, stream_num %u, receive_stream_samples %p.\n", reader, stream_num, receive_stream_samples);

    if (!async_reader_is_open(reader))
        return E_UNEXPECTED;
    return IWMSyncReader2_GetReadStreamSamples(reader->reader, stream_num, receive_stream_samples);
}

static HRESULT WINAPI WMReaderAdvanced_SetAllocateForOutput(IWMReaderAdvanced6 *iface, DWORD output, BOOL allocate)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    HRESULT hr;

    TRACE("reader %p, output %lu, allocate %d.\n", reader, output, allocate);

    EnterCriticalSection(&reader->read_cs);
    hr = IWMSyncReader2_SetAllocateForOutput(reader->reader, output, allocate ? reader->allocator : NULL);
    LeaveCriticalSection(&reader->read_cs);
    return hr;
}

static HRESULT WINAPI WMReaderAdvanced_GetAllocateForOutput(IWMReaderAdvanced6 *iface, DWORD output, BOOL *allocate)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    IWMReaderAllocatorEx *allocator;
    HRESULT hr;

    TRACE("reader %p, output %lu, allocate %p.\n", reader, output, allocate);

    if (FAILED(hr = IWMSyncReader2_GetAllocateForOutput(reader->reader, output, &allocator)))
        return hr;

    if ((*allocate = allocator != NULL))
        IWMReaderAllocatorEx_Release(allocator);

    return hr;
}

static HRESULT WINAPI WMReaderAdvanced_SetAllocateForStream(IWMReaderAdvanced6 *iface, WORD stream_number, BOOL allocate)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    HRESULT hr;

    TRACE("reader %p, stream_number %u, allocate %d.\n", reader, stream_number, allocate);

    EnterCriticalSection(&reader->read_cs);
    hr = IWMSyncReader2_SetAllocateForStream(reader->reader, stream_number, allocate ? reader->allocator : NULL);
    LeaveCriticalSection(&reader->read_cs);
    return hr;
}

static HRESULT WINAPI WMReaderAdvanced_GetAllocateForStream(IWMReaderAdvanced6 *iface, WORD stream_number, BOOL *allocate)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    IWMReaderAllocatorEx *allocator;
    HRESULT hr;

    TRACE("reader %p, stream_number %u, allocate %p.\n", reader, stream_number, allocate);

    if (FAILED(hr = IWMSyncReader2_GetAllocateForStream(reader->reader, stream_number, &allocator)))
        return hr;

    if ((*allocate = allocator != NULL))
        IWMReaderAllocatorEx_Release(allocator);

    return hr;
}

static HRESULT WINAPI WMReaderAdvanced_GetStatistics(IWMReaderAdvanced6 *iface, WM_READER_STATISTICS *statistics)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, statistics %p.\n", reader, statistics);

    if (!statistics)
        return E_POINTER;
    if (!async_reader_is_open(reader))
        return NS_E_INVALID_REQUEST;

    /* Only network sources receive and lose packets. */
    statistics->dwBandwidth = 0;
    statistics->cPacketsReceived = 0;
    statistics->cPacketsRecovered = 0;
    statistics->cPacketsLost = 0;
    statistics->wQuality = 100;
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced_SetClientInfo(IWMReaderAdvanced6 *iface, WM_READER_CLIENTINFO *client_info)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, client_info %p.\n", reader, client_info);

    /* The information is only sent to servers. */
    return client_info ? S_OK : E_INVALIDARG;
}

static HRESULT WINAPI WMReaderAdvanced_GetMaxOutputSampleSize(IWMReaderAdvanced6 *iface, DWORD output, DWORD *max)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, output %lu, max %p.\n", reader, output, max);

    if (!async_reader_is_open(reader))
        return ASF_E_INVALIDSTATE;
    return IWMSyncReader2_GetMaxOutputSampleSize(reader->reader, output, max);
}

static HRESULT WINAPI WMReaderAdvanced_GetMaxStreamSampleSize(IWMReaderAdvanced6 *iface,
        WORD stream_number, DWORD *size)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, stream_number %u, size %p.\n", reader, stream_number, size);

    return IWMSyncReader2_GetMaxStreamSampleSize(reader->reader, stream_number, size);
}

static HRESULT WINAPI WMReaderAdvanced_NotifyLateDelivery(IWMReaderAdvanced6 *iface, QWORD lateness)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    /* TODO: skip video frames to catch up */
    TRACE("reader %p, lateness %s.\n", reader, debugstr_time(lateness));
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced2_SetPlayMode(IWMReaderAdvanced6 *iface, WMT_PLAY_MODE mode)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, mode %d.\n", reader, mode);

    if (mode < WMT_PLAY_MODE_AUTOSELECT || mode > WMT_PLAY_MODE_STREAMING)
        return E_INVALIDARG;
    reader->play_mode = mode;
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced2_GetPlayMode(IWMReaderAdvanced6 *iface, WMT_PLAY_MODE *mode)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, mode %p.\n", reader, mode);

    if (!mode)
        return E_POINTER;
    /* Files are always played locally. */
    *mode = async_reader_is_open(reader) ? WMT_PLAY_MODE_LOCAL : reader->play_mode;
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced2_GetBufferProgress(IWMReaderAdvanced6 *iface, DWORD *percent, QWORD *buffering)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, percent %p, buffering %p.\n", reader, percent, buffering);

    if (!percent || !buffering)
        return E_POINTER;
    *percent = 0;
    *buffering = 0;
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced2_GetDownloadProgress(IWMReaderAdvanced6 *iface, DWORD *percent,
        QWORD *bytes_downloaded, QWORD *download)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, percent %p, bytes_downloaded %p, download %p.\n", reader, percent, bytes_downloaded, download);

    if (!percent || !bytes_downloaded || !download)
        return E_POINTER;
    *percent = 0;
    *bytes_downloaded = 0;
    *download = 0;
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced2_GetSaveAsProgress(IWMReaderAdvanced6 *iface, DWORD *percent)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, percent %p.\n", reader, percent);

    if (!percent)
        return E_POINTER;
    *percent = 0;
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced2_SaveFileAs(IWMReaderAdvanced6 *iface, const WCHAR *filename)
{
    struct async_reader *This = impl_from_IWMReaderAdvanced6(iface);
    FIXME("(%p)->(%s)\n", This, debugstr_w(filename));
    return E_NOTIMPL;
}

static HRESULT WINAPI WMReaderAdvanced2_GetProtocolName(IWMReaderAdvanced6 *iface, WCHAR *protocol, DWORD *protocol_len)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    HRESULT hr;

    TRACE("reader %p, protocol %p, protocol_len %p.\n", reader, protocol, protocol_len);

    if (!protocol_len)
        return E_POINTER;

    EnterCriticalSection(&reader->callback_cs);
    if (!reader->callback)
    {
        hr = ASF_E_INVALIDSTATE;
    }
    else if (!reader->url)
    {
        FIXME("Not implemented for streams.\n");
        hr = E_NOTIMPL;
    }
    else
    {
        hr = copy_string(L"file", protocol, protocol_len);
    }
    LeaveCriticalSection(&reader->callback_cs);
    return hr;
}

static HRESULT WINAPI WMReaderAdvanced2_StartAtMarker(IWMReaderAdvanced6 *iface, WORD marker_index,
        QWORD duration, float rate, void *context)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    TRACE("reader %p, marker_index %u, duration %s, rate %.8e, context %p.\n",
            reader, marker_index, debugstr_time(duration), rate, context);

    if (!async_reader_is_open(reader))
        return NS_E_INVALID_REQUEST;
    /* TODO: the reader does not report any markers yet */
    return E_INVALIDARG;
}

/* The settings which only the asynchronous reader has. */
/* TODO: samples are always decoded shortly before they are delivered, to buffers of their own */
static BOOL *async_reader_get_setting(struct async_reader *reader, DWORD output, const WCHAR *name)
{
    if (!wcscmp(name, L"JustInTimeDecode"))
        return &reader->delivery[output].just_in_time_decode;
    if (!wcscmp(name, L"SingleOutputBuffer"))
        return &reader->delivery[output].single_output_buffer;
    return NULL;
}

static bool async_reader_is_valid_output(struct async_reader *reader, DWORD output)
{
    WORD stream_number;

    return output < MAX_DELIVERY_OUTPUTS
            && SUCCEEDED(IWMSyncReader2_GetStreamNumberForOutput(reader->reader, output, &stream_number));
}

static HRESULT WINAPI WMReaderAdvanced2_GetOutputSetting(IWMReaderAdvanced6 *iface, DWORD output_num,
        const WCHAR *name, WMT_ATTR_DATATYPE *type, BYTE *value, WORD *length)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    WORD capacity;
    BOOL *setting;

    TRACE("reader %p, output %lu, name %s, type %p, value %p, length %p.\n",
            reader, output_num, debugstr_w(name), type, value, length);

    if (!name || !type || !length)
        return E_INVALIDARG;
    if (!async_reader_is_open(reader))
        return E_UNEXPECTED;
    if (!async_reader_is_valid_output(reader, output_num) || !wcscmp(name, L"DedicatedDeliveryThread"))
        return E_INVALIDARG;
    if (!(setting = async_reader_get_setting(reader, output_num, name)))
        return IWMSyncReader2_GetOutputSetting(reader->reader, output_num, name, type, value, length);

    capacity = *length;
    *length = sizeof(BOOL);
    if (value && capacity < sizeof(BOOL))
        return ASF_E_BUFFERTOOSMALL;
    *type = WMT_TYPE_BOOL;
    if (value)
        memcpy(value, setting, sizeof(BOOL));
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced2_SetOutputSetting(IWMReaderAdvanced6 *iface, DWORD output_num,
        const WCHAR *name, WMT_ATTR_DATATYPE type, const BYTE *value, WORD length)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    bool dedicated;
    BOOL *setting;

    TRACE("reader %p, output %lu, name %s, type %#x, value %p, length %u.\n",
            reader, output_num, debugstr_w(name), type, value, length);

    if (!name || !value)
        return E_INVALIDARG;
    if (!async_reader_is_open(reader))
        return E_UNEXPECTED;
    if (!async_reader_is_valid_output(reader, output_num))
        return E_INVALIDARG;

    dedicated = !wcscmp(name, L"DedicatedDeliveryThread");
    setting = async_reader_get_setting(reader, output_num, name);
    if (!dedicated && !setting)
        return IWMSyncReader2_SetOutputSetting(reader->reader, output_num, name, type, value, length);
    if (type != WMT_TYPE_BOOL || length != sizeof(BOOL))
        return E_INVALIDARG;

    EnterCriticalSection(&reader->callback_cs);
    if (dedicated)
        reader->delivery[output_num].dedicated = !!*(const BOOL *)value;
    else
        *setting = *(const BOOL *)value;
    LeaveCriticalSection(&reader->callback_cs);
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced2_Preroll(IWMReaderAdvanced6 *iface, QWORD start, QWORD duration, float rate)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    HRESULT hr = S_OK;

    TRACE("reader %p, start %s, duration %s, rate %.8e.\n",
            reader, debugstr_time(start), debugstr_time(duration), rate);

    EnterCriticalSection(&reader->callback_cs);
    if (!reader->callback)
        hr = E_UNEXPECTED;
    else
        reader->preroll_pending = true;
    LeaveCriticalSection(&reader->callback_cs);
    WakeConditionVariable(&reader->callback_cv);
    return hr;
}

static HRESULT WINAPI WMReaderAdvanced2_SetLogClientID(IWMReaderAdvanced6 *iface, BOOL log_client_id)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, log_client_id %d.\n", reader, log_client_id);

    reader->log_client_id = log_client_id;
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced2_GetLogClientID(IWMReaderAdvanced6 *iface, BOOL *log_client_id)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, log_client_id %p.\n", reader, log_client_id);

    if (!log_client_id)
        return E_INVALIDARG;
    *log_client_id = reader->log_client_id;
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced2_StopBuffering(IWMReaderAdvanced6 *iface)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    TRACE("reader %p.\n", reader);

    /* Local files are not buffered */
    return async_reader_is_open(reader) ? S_OK : E_UNEXPECTED;
}

static HRESULT WINAPI WMReaderAdvanced2_OpenStream(IWMReaderAdvanced6 *iface,
        IStream *stream, IWMReaderCallback *callback, void *context)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    HRESULT hr;

    TRACE("reader %p, stream %p, callback %p, context %p.\n", reader, stream, callback, context);

    EnterCriticalSection(&reader->cs);

    if (SUCCEEDED(hr = IWMSyncReader2_OpenStream(reader->reader, stream))
            && FAILED(hr = async_reader_open(reader, callback, context)))
        IWMSyncReader2_Close(reader->reader);

    LeaveCriticalSection(&reader->cs);
    return hr;
}

static HRESULT WINAPI WMReaderAdvanced3_StopNetStreaming(IWMReaderAdvanced6 *iface)
{
    struct async_reader *This = impl_from_IWMReaderAdvanced6(iface);
    FIXME("(%p)\n", This);
    return E_NOTIMPL;
}

static HRESULT async_reader_get_duration(struct async_reader *reader, QWORD *duration)
{
    WORD stream_number = 0, size = sizeof(*duration);
    IWMHeaderInfo *header_info;
    WMT_ATTR_DATATYPE type;
    HRESULT hr;

    if (FAILED(hr = IWMSyncReader2_QueryInterface(reader->reader, &IID_IWMHeaderInfo, (void **)&header_info)))
        return hr;
    hr = IWMHeaderInfo_GetAttributeByName(header_info, &stream_number, L"Duration", &type, (BYTE *)duration, &size);
    IWMHeaderInfo_Release(header_info);
    return hr;
}

static HRESULT WINAPI WMReaderAdvanced3_StartAtPosition(IWMReaderAdvanced6 *iface, WORD stream_num,
        void *offset_start, void *duration, WMT_OFFSET_FORMAT format, float rate, void *context)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    QWORD start, length, file_duration;

    TRACE("reader %p, stream_num %u, offset_start %p, duration %p, format %d, rate %.8e, context %p.\n",
            reader, stream_num, offset_start, duration, format, rate, context);

    if (!offset_start || !duration)
        return E_INVALIDARG;
    if (!async_reader_is_open(reader))
        return NS_E_INVALID_REQUEST;

    if (format != WMT_OFFSET_FORMAT_100NS && format != WMT_OFFSET_FORMAT_100NS_APPROXIMATE)
    {
        FIXME("Unsupported offset format %d.\n", format);
        return NS_E_INVALID_REQUEST;
    }
    if (rate != 1.0f)
    {
        FIXME("Unsupported rate %.8e.\n", rate);
        return NS_E_INVALID_REQUEST;
    }

    memcpy(&start, offset_start, sizeof(start));
    memcpy(&length, duration, sizeof(length));

    if (start != WM_START_CURRENTPOSITION && SUCCEEDED(async_reader_get_duration(reader, &file_duration))
            && start > file_duration)
        return NS_E_INVALID_REQUEST;

    return WMReader_Start(&reader->IWMReader_iface, start, length, rate, context);
}

static HRESULT WINAPI WMReaderAdvanced4_GetLanguageCount(IWMReaderAdvanced6 *iface, DWORD output_num, WORD *language_count)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    WORD stream_number;

    TRACE("reader %p, output_num %lu, language_count %p.\n", reader, output_num, language_count);

    if (!language_count)
        return E_POINTER;
    if (!async_reader_is_open(reader))
        return E_UNEXPECTED;
    if (FAILED(IWMSyncReader2_GetStreamNumberForOutput(reader->reader, output_num, &stream_number)))
        return E_INVALIDARG;

    /* TODO: streams which only differ in their language share an output */
    *language_count = 1;
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced4_GetLanguage(IWMReaderAdvanced6 *iface, DWORD output_num,
       WORD language, WCHAR *language_string, WORD *language_string_len)
{
    static const WCHAR default_language[] = L"en-us";
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    WORD stream_number, capacity;

    TRACE("reader %p, output %lu, language %#x, language_string %p, language_string_len %p.\n",
            reader, output_num, language, language_string, language_string_len);

    if (!language_string_len)
        return E_INVALIDARG;
    if (!async_reader_is_open(reader))
        return E_UNEXPECTED;
    if (language || FAILED(IWMSyncReader2_GetStreamNumberForOutput(reader->reader, output_num, &stream_number)))
        return E_INVALIDARG;

    /* TODO: the language list of ASF files, native reports this for files without one */
    capacity = *language_string_len;
    *language_string_len = ARRAYSIZE(default_language);
    if (!language_string)
        return S_OK;
    if (capacity < ARRAYSIZE(default_language))
        return NS_E_SDK_BUFFERTOOSMALL;
    memcpy(language_string, default_language, sizeof(default_language));
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced4_GetMaxSpeedFactor(IWMReaderAdvanced6 *iface, double *factor)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, factor %p.\n", reader, factor);

    if (!factor)
        return E_POINTER;
    *factor = async_reader_is_open(reader) ? DBL_MAX : 0.0;
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced4_IsUsingFastCache(IWMReaderAdvanced6 *iface, BOOL *using_fast_cache)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, using_fast_cache %p.\n", reader, using_fast_cache);

    if (!using_fast_cache)
        return E_POINTER;
    *using_fast_cache = FALSE;
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced4_AddLogParam(IWMReaderAdvanced6 *iface, const WCHAR *namespace,
        const WCHAR *name, const WCHAR *value)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    /* The log is only sent to servers. */
    TRACE("reader %p, namespace %s, name %s, value %s.\n",
            reader, debugstr_w(namespace), debugstr_w(name), debugstr_w(value));
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced4_SendLogParams(IWMReaderAdvanced6 *iface)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p.\n", reader);
    return S_FALSE;
}

static HRESULT WINAPI WMReaderAdvanced4_CanSaveFileAs(IWMReaderAdvanced6 *iface, BOOL *can_save)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    TRACE("reader %p, can_save %p.\n", reader, can_save);

    if (!can_save)
        return E_POINTER;
    *can_save = FALSE;
    return S_OK;
}

static HRESULT WINAPI WMReaderAdvanced4_CancelSaveFileAs(IWMReaderAdvanced6 *iface)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    TRACE("reader %p.\n", reader);

    /* TODO: SaveFileAs is not implemented, so there is never one to cancel */
    return async_reader_is_open(reader) ? S_OK : E_INVALIDARG;
}

static HRESULT WINAPI WMReaderAdvanced4_GetURL(IWMReaderAdvanced6 *iface, WCHAR *url, DWORD *url_len)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    HRESULT hr;

    TRACE("reader %p, url %p, url_len %p.\n", reader, url, url_len);

    if (!url_len)
        return E_POINTER;

    EnterCriticalSection(&reader->callback_cs);
    if (!reader->callback)
    {
        hr = ASF_E_INVALIDSTATE;
    }
    else if (!reader->url)
    {
        FIXME("Not implemented for streams.\n");
        hr = E_NOTIMPL;
    }
    else
    {
        hr = copy_string(reader->url, url, url_len);
    }
    LeaveCriticalSection(&reader->callback_cs);
    return hr;
}

static HRESULT WINAPI WMReaderAdvanced5_SetPlayerHook(IWMReaderAdvanced6 *iface, DWORD output_num, IWMPlayerHook *hook)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);
    TRACE("reader %p, output %lu, hook %p.\n", reader, output_num, hook);

    /* Native does not implement this for audio either */
    return async_reader_is_open(reader) ? E_NOTIMPL : E_UNEXPECTED;
}

static HRESULT WINAPI WMReaderAdvanced6_SetProtectStreamSamples(IWMReaderAdvanced6 *iface, BYTE *cert,
        DWORD cert_size, DWORD cert_type, DWORD flags, BYTE *initialization_vector, DWORD *initialization_vector_size)
{
    struct async_reader *reader = impl_from_IWMReaderAdvanced6(iface);

    FIXME("reader %p, cert %p, cert_size %lu, cert_type %#lx, flags %#lx, vector %p, vector_size %p, stub!\n",
            reader, cert, cert_size, cert_type, flags, initialization_vector, initialization_vector_size);

    return E_NOTIMPL;
}

static const IWMReaderAdvanced6Vtbl WMReaderAdvanced6Vtbl = {
    WMReaderAdvanced_QueryInterface,
    WMReaderAdvanced_AddRef,
    WMReaderAdvanced_Release,
    WMReaderAdvanced_SetUserProvidedClock,
    WMReaderAdvanced_GetUserProvidedClock,
    WMReaderAdvanced_DeliverTime,
    WMReaderAdvanced_SetManualStreamSelection,
    WMReaderAdvanced_GetManualStreamSelection,
    WMReaderAdvanced_SetStreamsSelected,
    WMReaderAdvanced_GetStreamSelected,
    WMReaderAdvanced_SetReceiveSelectionCallbacks,
    WMReaderAdvanced_GetReceiveSelectionCallbacks,
    WMReaderAdvanced_SetReceiveStreamSamples,
    WMReaderAdvanced_GetReceiveStreamSamples,
    WMReaderAdvanced_SetAllocateForOutput,
    WMReaderAdvanced_GetAllocateForOutput,
    WMReaderAdvanced_SetAllocateForStream,
    WMReaderAdvanced_GetAllocateForStream,
    WMReaderAdvanced_GetStatistics,
    WMReaderAdvanced_SetClientInfo,
    WMReaderAdvanced_GetMaxOutputSampleSize,
    WMReaderAdvanced_GetMaxStreamSampleSize,
    WMReaderAdvanced_NotifyLateDelivery,
    WMReaderAdvanced2_SetPlayMode,
    WMReaderAdvanced2_GetPlayMode,
    WMReaderAdvanced2_GetBufferProgress,
    WMReaderAdvanced2_GetDownloadProgress,
    WMReaderAdvanced2_GetSaveAsProgress,
    WMReaderAdvanced2_SaveFileAs,
    WMReaderAdvanced2_GetProtocolName,
    WMReaderAdvanced2_StartAtMarker,
    WMReaderAdvanced2_GetOutputSetting,
    WMReaderAdvanced2_SetOutputSetting,
    WMReaderAdvanced2_Preroll,
    WMReaderAdvanced2_SetLogClientID,
    WMReaderAdvanced2_GetLogClientID,
    WMReaderAdvanced2_StopBuffering,
    WMReaderAdvanced2_OpenStream,
    WMReaderAdvanced3_StopNetStreaming,
    WMReaderAdvanced3_StartAtPosition,
    WMReaderAdvanced4_GetLanguageCount,
    WMReaderAdvanced4_GetLanguage,
    WMReaderAdvanced4_GetMaxSpeedFactor,
    WMReaderAdvanced4_IsUsingFastCache,
    WMReaderAdvanced4_AddLogParam,
    WMReaderAdvanced4_SendLogParams,
    WMReaderAdvanced4_CanSaveFileAs,
    WMReaderAdvanced4_CancelSaveFileAs,
    WMReaderAdvanced4_GetURL,
    WMReaderAdvanced5_SetPlayerHook,
    WMReaderAdvanced6_SetProtectStreamSamples
};

static struct async_reader *impl_from_IWMReaderAccelerator(IWMReaderAccelerator *iface)
{
    return CONTAINING_RECORD(iface, struct async_reader, IWMReaderAccelerator_iface);
}

static HRESULT WINAPI reader_accl_QueryInterface(IWMReaderAccelerator *iface, REFIID iid, void **out)
{
    struct async_reader *reader = impl_from_IWMReaderAccelerator(iface);
    return IWMReader_QueryInterface(&reader->IWMReader_iface, iid, out);
}

static ULONG WINAPI reader_accl_AddRef(IWMReaderAccelerator *iface)
{
    struct async_reader *reader = impl_from_IWMReaderAccelerator(iface);
    return IWMReader_AddRef(&reader->IWMReader_iface);
}

static ULONG WINAPI reader_accl_Release(IWMReaderAccelerator *iface)
{
    struct async_reader *reader = impl_from_IWMReaderAccelerator(iface);
    return IWMReader_Release(&reader->IWMReader_iface);
}

static HRESULT WINAPI reader_accl_GetCodecInterface(IWMReaderAccelerator *iface, DWORD output, REFIID riid, void **codec)
{
    struct async_reader *reader = impl_from_IWMReaderAccelerator(iface);

    FIXME("reader %p, output %lu, iid %s, codec %p, stub!\n", reader, output, debugstr_guid(riid), codec);

    return E_NOTIMPL;
}

static HRESULT WINAPI reader_accl_Notify(IWMReaderAccelerator *iface, DWORD output, WM_MEDIA_TYPE *subtype)
{
    struct async_reader *reader = impl_from_IWMReaderAccelerator(iface);

    FIXME("reader %p, output %lu, subtype %p, stub!\n", reader, output, subtype);

    return E_NOTIMPL;
}

static const IWMReaderAcceleratorVtbl WMReaderAcceleratorVtbl = {
    reader_accl_QueryInterface,
    reader_accl_AddRef,
    reader_accl_Release,
    reader_accl_GetCodecInterface,
    reader_accl_Notify
};

static struct async_reader *impl_from_IWMReaderNetworkConfig2(IWMReaderNetworkConfig2 *iface)
{
    return CONTAINING_RECORD(iface, struct async_reader, IWMReaderNetworkConfig2_iface);
}

static HRESULT WINAPI networkconfig_QueryInterface(IWMReaderNetworkConfig2 *iface, REFIID iid, void **out)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return IWMReader_QueryInterface(&reader->IWMReader_iface, iid, out);
}

static ULONG WINAPI networkconfig_AddRef(IWMReaderNetworkConfig2 *iface)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return IWMReader_AddRef(&reader->IWMReader_iface);
}

static ULONG WINAPI networkconfig_Release(IWMReaderNetworkConfig2 *iface)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return IWMReader_Release(&reader->IWMReader_iface);
}

static HRESULT network_config_get_flag(struct async_reader *reader, enum network_flag flag, BOOL *value)
{
    HRESULT hr;

    TRACE("reader %p, flag %d, value %p.\n", reader, flag, value);

    if (!value)
        return E_POINTER;

    EnterCriticalSection(&reader->callback_cs);
    *value = reader->network.flags[flag];
    /* Default values are reported with S_FALSE */
    hr = reader->network.flags_set[flag] ? S_OK : S_FALSE;
    LeaveCriticalSection(&reader->callback_cs);
    return hr;
}

static HRESULT network_config_set_flag(struct async_reader *reader, enum network_flag flag, BOOL value)
{
    TRACE("reader %p, flag %d, value %d.\n", reader, flag, value);

    EnterCriticalSection(&reader->callback_cs);
    reader->network.flags[flag] = value;
    reader->network.flags_set[flag] = true;
    LeaveCriticalSection(&reader->callback_cs);
    return S_OK;
}

static HRESULT network_config_get_proxy(struct async_reader *reader, const WCHAR *protocol, struct proxy_config **proxy)
{
    if (!protocol)
        return E_POINTER;
    if (!wcsicmp(protocol, L"http"))
        *proxy = &reader->network.proxies[0];
    else if (!wcsicmp(protocol, L"rtsp"))
        *proxy = &reader->network.proxies[1];
    else
        return NS_E_UNKNOWN_PROTOCOL;
    return S_OK;
}

static HRESULT network_config_set_string(struct async_reader *reader, WCHAR **string, const WCHAR *value)
{
    WCHAR *copy = NULL;

    if (value && !(copy = wcsdup(value)))
        return E_OUTOFMEMORY;

    EnterCriticalSection(&reader->callback_cs);
    free(*string);
    *string = copy;
    LeaveCriticalSection(&reader->callback_cs);
    return S_OK;
}

static HRESULT WINAPI networkconfig_GetBufferingTime(IWMReaderNetworkConfig2 *iface, QWORD *buffering_time)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);

    TRACE("reader %p, buffering_time %p.\n", reader, buffering_time);

    if (!buffering_time)
        return E_POINTER;
    *buffering_time = reader->network.buffering_time;
    return S_OK;
}

static HRESULT WINAPI networkconfig_SetBufferingTime(IWMReaderNetworkConfig2 *iface, QWORD buffering_time)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);

    TRACE("reader %p, buffering_time %s.\n", reader, debugstr_time(buffering_time));

    reader->network.buffering_time = buffering_time;
    return S_OK;
}

static HRESULT WINAPI networkconfig_GetUDPPortRanges(IWMReaderNetworkConfig2 *iface, WM_PORT_NUMBER_RANGE *array,
        DWORD *ranges)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    HRESULT hr = S_OK;
    DWORD capacity;

    TRACE("reader %p, array %p, ranges %p.\n", reader, array, ranges);

    if (!ranges)
        return E_POINTER;

    EnterCriticalSection(&reader->callback_cs);
    capacity = *ranges;
    *ranges = reader->network.port_range_count;
    if (array && capacity < *ranges)
        hr = ASF_E_BUFFERTOOSMALL;
    else if (array && *ranges)
        memcpy(array, reader->network.port_ranges, *ranges * sizeof(*array));
    LeaveCriticalSection(&reader->callback_cs);
    return hr;
}

static HRESULT WINAPI networkconfig_SetUDPPortRanges(IWMReaderNetworkConfig2 *iface,
        WM_PORT_NUMBER_RANGE *ranges, DWORD count)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    WM_PORT_NUMBER_RANGE *copy = NULL;

    TRACE("reader %p, ranges %p, count %lu.\n", reader, ranges, count);

    if (count)
    {
        if (!ranges)
            return E_POINTER;
        if (!(copy = calloc(count, sizeof(*copy))))
            return E_OUTOFMEMORY;
        memcpy(copy, ranges, count * sizeof(*copy));
    }

    EnterCriticalSection(&reader->callback_cs);
    free(reader->network.port_ranges);
    reader->network.port_ranges = copy;
    reader->network.port_range_count = count;
    LeaveCriticalSection(&reader->callback_cs);
    return S_OK;
}

static HRESULT WINAPI networkconfig_GetProxySettings(IWMReaderNetworkConfig2 *iface, const WCHAR *protocol,
        WMT_PROXY_SETTINGS *proxy)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    struct proxy_config *config;
    HRESULT hr;

    TRACE("reader %p, protocol %s, proxy %p.\n", reader, debugstr_w(protocol), proxy);

    if (!proxy)
        return E_POINTER;
    if (SUCCEEDED(hr = network_config_get_proxy(reader, protocol, &config)))
        *proxy = config->settings;
    return hr;
}

static HRESULT WINAPI networkconfig_SetProxySettings(IWMReaderNetworkConfig2 *iface, const WCHAR *protocol,
        WMT_PROXY_SETTINGS proxy)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    struct proxy_config *config;
    HRESULT hr;

    TRACE("reader %p, protocol %s, proxy %#lx.\n", reader, debugstr_w(protocol), (DWORD)proxy);

    if (SUCCEEDED(hr = network_config_get_proxy(reader, protocol, &config)))
        config->settings = proxy;
    return hr;
}

static HRESULT WINAPI networkconfig_GetProxyHostName(IWMReaderNetworkConfig2 *iface, const WCHAR *protocol,
        WCHAR *hostname, DWORD *size)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    struct proxy_config *config;
    HRESULT hr;

    TRACE("reader %p, protocol %s, hostname %p, size %p.\n", reader, debugstr_w(protocol), hostname, size);

    if (!size)
        return E_POINTER;
    if (FAILED(hr = network_config_get_proxy(reader, protocol, &config)))
        return hr;

    EnterCriticalSection(&reader->callback_cs);
    hr = copy_string(config->hostname ? config->hostname : L"", hostname, size);
    LeaveCriticalSection(&reader->callback_cs);
    return hr;
}

static HRESULT WINAPI networkconfig_SetProxyHostName(IWMReaderNetworkConfig2 *iface, const WCHAR *protocol,
        const WCHAR *hostname)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    struct proxy_config *config;
    HRESULT hr;

    TRACE("reader %p, protocol %s, hostname %s.\n", reader, debugstr_w(protocol), debugstr_w(hostname));

    if (FAILED(hr = network_config_get_proxy(reader, protocol, &config)))
        return hr;
    return network_config_set_string(reader, &config->hostname, hostname);
}

static HRESULT WINAPI networkconfig_GetProxyPort(IWMReaderNetworkConfig2 *iface, const WCHAR *protocol,
        DWORD *port)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    struct proxy_config *config;
    HRESULT hr;

    TRACE("reader %p, protocol %s, port %p.\n", reader, debugstr_w(protocol), port);

    if (!port)
        return E_POINTER;
    if (SUCCEEDED(hr = network_config_get_proxy(reader, protocol, &config)))
        *port = config->port;
    return hr;
}

static HRESULT WINAPI networkconfig_SetProxyPort(IWMReaderNetworkConfig2 *iface, const WCHAR *protocol,
        DWORD port)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    struct proxy_config *config;
    HRESULT hr;

    TRACE("reader %p, protocol %s, port %#lx.\n", reader, debugstr_w(protocol), (DWORD)port);

    if (SUCCEEDED(hr = network_config_get_proxy(reader, protocol, &config)))
        config->port = port;
    return hr;
}

static HRESULT WINAPI networkconfig_GetProxyExceptionList(IWMReaderNetworkConfig2 *iface, const WCHAR *protocol,
        WCHAR *exceptions, DWORD *count)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    struct proxy_config *config;
    HRESULT hr;

    TRACE("reader %p, protocol %s, exceptions %p, count %p.\n", reader, debugstr_w(protocol), exceptions, count);

    if (!count)
        return E_POINTER;
    if (FAILED(hr = network_config_get_proxy(reader, protocol, &config)))
        return hr;

    EnterCriticalSection(&reader->callback_cs);
    hr = copy_string(config->exceptions ? config->exceptions : L"", exceptions, count);
    LeaveCriticalSection(&reader->callback_cs);
    return hr;
}

static HRESULT WINAPI networkconfig_SetProxyExceptionList(IWMReaderNetworkConfig2 *iface, const WCHAR *protocol,
        const WCHAR *exceptions)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    struct proxy_config *config;
    HRESULT hr;

    TRACE("reader %p, protocol %s, exceptions %s.\n", reader, debugstr_w(protocol), debugstr_w(exceptions));

    if (FAILED(hr = network_config_get_proxy(reader, protocol, &config)))
        return hr;
    return network_config_set_string(reader, &config->exceptions, exceptions);
}

static HRESULT WINAPI networkconfig_GetProxyBypassForLocal(IWMReaderNetworkConfig2 *iface, const WCHAR *protocol,
        BOOL *bypass)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    struct proxy_config *config;
    HRESULT hr;

    TRACE("reader %p, protocol %s, bypass %p.\n", reader, debugstr_w(protocol), bypass);

    if (!bypass)
        return E_POINTER;
    if (SUCCEEDED(hr = network_config_get_proxy(reader, protocol, &config)))
        *bypass = config->bypass_for_local;
    return hr;
}

static HRESULT WINAPI networkconfig_SetProxyBypassForLocal(IWMReaderNetworkConfig2 *iface, const WCHAR *protocol,
        BOOL bypass)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    struct proxy_config *config;
    HRESULT hr;

    TRACE("reader %p, protocol %s, bypass %#lx.\n", reader, debugstr_w(protocol), (DWORD)bypass);

    if (SUCCEEDED(hr = network_config_get_proxy(reader, protocol, &config)))
        config->bypass_for_local = bypass;
    return hr;
}

static HRESULT WINAPI networkconfig_GetForceRerunAutoProxyDetection(IWMReaderNetworkConfig2 *iface, BOOL *enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return network_config_get_flag(reader, NETWORK_FLAG_RERUN_PROXY_DETECTION, enable);
}

static HRESULT WINAPI networkconfig_SetForceRerunAutoProxyDetection(IWMReaderNetworkConfig2 *iface, BOOL enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return network_config_set_flag(reader, NETWORK_FLAG_RERUN_PROXY_DETECTION, enable);
}

static HRESULT WINAPI networkconfig_GetEnableMulticast(IWMReaderNetworkConfig2 *iface, BOOL *enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return network_config_get_flag(reader, NETWORK_FLAG_MULTICAST, enable);
}

static HRESULT WINAPI networkconfig_SetEnableMulticast(IWMReaderNetworkConfig2 *iface, BOOL enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return network_config_set_flag(reader, NETWORK_FLAG_MULTICAST, enable);
}

static HRESULT WINAPI networkconfig_GetEnableHTTP(IWMReaderNetworkConfig2 *iface, BOOL *enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return network_config_get_flag(reader, NETWORK_FLAG_HTTP, enable);
}

static HRESULT WINAPI networkconfig_SetEnableHTTP(IWMReaderNetworkConfig2 *iface, BOOL enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return network_config_set_flag(reader, NETWORK_FLAG_HTTP, enable);
}

static HRESULT WINAPI networkconfig_GetEnableUDP(IWMReaderNetworkConfig2 *iface, BOOL *enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return network_config_get_flag(reader, NETWORK_FLAG_UDP, enable);
}

static HRESULT WINAPI networkconfig_SetEnableUDP(IWMReaderNetworkConfig2 *iface, BOOL enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return network_config_set_flag(reader, NETWORK_FLAG_UDP, enable);
}

static HRESULT WINAPI networkconfig_GetEnableTCP(IWMReaderNetworkConfig2 *iface, BOOL *enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return network_config_get_flag(reader, NETWORK_FLAG_TCP, enable);
}

static HRESULT WINAPI networkconfig_SetEnableTCP(IWMReaderNetworkConfig2 *iface, BOOL enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return network_config_set_flag(reader, NETWORK_FLAG_TCP, enable);
}

static HRESULT WINAPI networkconfig_ResetProtocolRollover(IWMReaderNetworkConfig2 *iface)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    TRACE("reader %p.\n", reader);

    return S_OK;
}

static HRESULT WINAPI networkconfig_GetConnectionBandwidth(IWMReaderNetworkConfig2 *iface, DWORD *bandwidth)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    TRACE("reader %p, bandwidth %p.\n", reader, bandwidth);

    if (!bandwidth)
        return E_POINTER;
    *bandwidth = reader->network.bandwidth;
    return S_OK;
}

static HRESULT WINAPI networkconfig_SetConnectionBandwidth(IWMReaderNetworkConfig2 *iface, DWORD bandwidth)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    TRACE("reader %p, bandwidth %lu.\n", reader, bandwidth);

    if (async_reader_is_open(reader))
        return ASF_E_INVALIDSTATE;
    reader->network.bandwidth = bandwidth;
    return S_OK;
}

static const WCHAR *const network_protocols[] =
{
    L"HTTP", L"ASFM", L"RTSP", L"XSDP", L"RTP", L"RTSPA", L"RTSPT", L"RTSPU", L"RTSPM",
};

static HRESULT WINAPI networkconfig_GetNumProtocolsSupported(IWMReaderNetworkConfig2 *iface, DWORD *protocols)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    TRACE("reader %p, protocols %p.\n", reader, protocols);

    if (!protocols)
        return E_POINTER;
    *protocols = ARRAYSIZE(network_protocols);
    return S_OK;
}

static HRESULT WINAPI networkconfig_GetSupportedProtocolName(IWMReaderNetworkConfig2 *iface, DWORD protocol_num,
        WCHAR *protocol, DWORD *size)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    TRACE("reader %p, index %lu, protocol %p, size %p.\n", reader, protocol_num, protocol, size);

    if (!size)
        return E_POINTER;
    if (protocol_num >= ARRAYSIZE(network_protocols))
        return ASF_E_NOTFOUND;
    return copy_string(network_protocols[protocol_num], protocol, size);
}

static HRESULT WINAPI networkconfig_AddLoggingUrl(IWMReaderNetworkConfig2 *iface, const WCHAR *url)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    WCHAR **urls, *copy;
    HRESULT hr = S_OK;

    TRACE("reader %p, url %s.\n", reader, debugstr_w(url));

    if (!url)
        return E_POINTER;
    if (!(copy = wcsdup(url)))
        return E_OUTOFMEMORY;

    EnterCriticalSection(&reader->callback_cs);
    if ((urls = realloc(reader->network.logging_urls, (reader->network.logging_url_count + 1) * sizeof(*urls))))
    {
        urls[reader->network.logging_url_count++] = copy;
        reader->network.logging_urls = urls;
    }
    else
    {
        free(copy);
        hr = E_OUTOFMEMORY;
    }
    LeaveCriticalSection(&reader->callback_cs);
    return hr;
}

static HRESULT WINAPI networkconfig_GetLoggingUrl(IWMReaderNetworkConfig2 *iface, DWORD index, WCHAR *url,
        DWORD *size)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    HRESULT hr;

    TRACE("reader %p, index %lu, url %p, size %p.\n", reader, index, url, size);

    if (!size)
        return E_POINTER;

    EnterCriticalSection(&reader->callback_cs);
    if (index >= reader->network.logging_url_count)
        hr = E_INVALIDARG;
    else
        hr = copy_string(reader->network.logging_urls[index], url, size);
    LeaveCriticalSection(&reader->callback_cs);
    return hr;
}

static HRESULT WINAPI networkconfig_GetLoggingUrlCount(IWMReaderNetworkConfig2 *iface, DWORD *count)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    TRACE("reader %p, count %p.\n", reader, count);

    if (!count)
        return E_POINTER;
    *count = reader->network.logging_url_count;
    return S_OK;
}

static HRESULT WINAPI networkconfig_ResetLoggingUrlList(IWMReaderNetworkConfig2 *iface)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    TRACE("reader %p.\n", reader);

    EnterCriticalSection(&reader->callback_cs);
    network_config_reset_logging_urls(&reader->network);
    LeaveCriticalSection(&reader->callback_cs);
    return S_OK;
}

static HRESULT WINAPI networkconfig_GetEnableContentCaching(IWMReaderNetworkConfig2 *iface, BOOL *enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    TRACE("reader %p, enable %p.\n", reader, enable);

    if (!enable)
        return E_POINTER;
    *enable = reader->network.content_caching;
    return S_OK;
}

static HRESULT WINAPI networkconfig_SetEnableContentCaching(IWMReaderNetworkConfig2 *iface, BOOL enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    TRACE("reader %p, enable %d.\n", reader, enable);

    reader->network.content_caching = enable;
    return S_OK;
}

static HRESULT WINAPI networkconfig_GetEnableFastCache(IWMReaderNetworkConfig2 *iface, BOOL *enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return network_config_get_flag(reader, NETWORK_FLAG_FAST_CACHE, enable);
}

static HRESULT WINAPI networkconfig_SetEnableFastCache(IWMReaderNetworkConfig2 *iface, BOOL enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return network_config_set_flag(reader, NETWORK_FLAG_FAST_CACHE, enable);
}

static HRESULT WINAPI networkconfig_GetAcceleratedStreamingDuration(IWMReaderNetworkConfig2 *iface, QWORD *duration)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    TRACE("reader %p, duration %p.\n", reader, duration);

    if (!duration)
        return E_POINTER;
    *duration = reader->network.accelerated_streaming_duration;
    return S_OK;
}

static HRESULT WINAPI networkconfig_SetAcceleratedStreamingDuration(IWMReaderNetworkConfig2 *iface, QWORD duration)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    TRACE("reader %p, duration %I64u.\n", reader, duration);

    reader->network.accelerated_streaming_duration = duration;
    return S_OK;
}

static HRESULT WINAPI networkconfig_GetAutoReconnectLimit(IWMReaderNetworkConfig2 *iface, DWORD *limit)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    TRACE("reader %p, limit %p.\n", reader, limit);

    if (!limit)
        return E_POINTER;
    *limit = reader->network.reconnect_limit;
    return reader->network.reconnect_limit_set ? S_OK : S_FALSE;
}

static HRESULT WINAPI networkconfig_SetAutoReconnectLimit(IWMReaderNetworkConfig2 *iface, DWORD limit)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    TRACE("reader %p, limit %lu.\n", reader, limit);

    reader->network.reconnect_limit = limit;
    reader->network.reconnect_limit_set = true;
    return S_OK;
}

static HRESULT WINAPI networkconfig_GetEnableResends(IWMReaderNetworkConfig2 *iface, BOOL *enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return network_config_get_flag(reader, NETWORK_FLAG_RESENDS, enable);
}

static HRESULT WINAPI networkconfig_SetEnableResends(IWMReaderNetworkConfig2 *iface, BOOL enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return network_config_set_flag(reader, NETWORK_FLAG_RESENDS, enable);
}

static HRESULT WINAPI networkconfig_GetEnableThinning(IWMReaderNetworkConfig2 *iface, BOOL *enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return network_config_get_flag(reader, NETWORK_FLAG_THINNING, enable);
}

static HRESULT WINAPI networkconfig_SetEnableThinning(IWMReaderNetworkConfig2 *iface, BOOL enable)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    return network_config_set_flag(reader, NETWORK_FLAG_THINNING, enable);
}

static HRESULT WINAPI networkconfig_GetMaxNetPacketSize(IWMReaderNetworkConfig2 *iface, DWORD *packet_size)
{
    struct async_reader *reader = impl_from_IWMReaderNetworkConfig2(iface);
    TRACE("reader %p, packet_size %p.\n", reader, packet_size);

    if (!packet_size)
        return E_POINTER;
    *packet_size = 65535;
    return S_OK;
}

static const IWMReaderNetworkConfig2Vtbl WMReaderNetworkConfig2Vtbl =
{
    networkconfig_QueryInterface,
    networkconfig_AddRef,
    networkconfig_Release,
    networkconfig_GetBufferingTime,
    networkconfig_SetBufferingTime,
    networkconfig_GetUDPPortRanges,
    networkconfig_SetUDPPortRanges,
    networkconfig_GetProxySettings,
    networkconfig_SetProxySettings,
    networkconfig_GetProxyHostName,
    networkconfig_SetProxyHostName,
    networkconfig_GetProxyPort,
    networkconfig_SetProxyPort,
    networkconfig_GetProxyExceptionList,
    networkconfig_SetProxyExceptionList,
    networkconfig_GetProxyBypassForLocal,
    networkconfig_SetProxyBypassForLocal,
    networkconfig_GetForceRerunAutoProxyDetection,
    networkconfig_SetForceRerunAutoProxyDetection,
    networkconfig_GetEnableMulticast,
    networkconfig_SetEnableMulticast,
    networkconfig_GetEnableHTTP,
    networkconfig_SetEnableHTTP,
    networkconfig_GetEnableUDP,
    networkconfig_SetEnableUDP,
    networkconfig_GetEnableTCP,
    networkconfig_SetEnableTCP,
    networkconfig_ResetProtocolRollover,
    networkconfig_GetConnectionBandwidth,
    networkconfig_SetConnectionBandwidth,
    networkconfig_GetNumProtocolsSupported,
    networkconfig_GetSupportedProtocolName,
    networkconfig_AddLoggingUrl,
    networkconfig_GetLoggingUrl,
    networkconfig_GetLoggingUrlCount,
    networkconfig_ResetLoggingUrlList,
    networkconfig_GetEnableContentCaching,
    networkconfig_SetEnableContentCaching,
    networkconfig_GetEnableFastCache,
    networkconfig_SetEnableFastCache,
    networkconfig_GetAcceleratedStreamingDuration,
    networkconfig_SetAcceleratedStreamingDuration,
    networkconfig_GetAutoReconnectLimit,
    networkconfig_SetAutoReconnectLimit,
    networkconfig_GetEnableResends,
    networkconfig_SetEnableResends,
    networkconfig_GetEnableThinning,
    networkconfig_SetEnableThinning,
    networkconfig_GetMaxNetPacketSize
};

static struct async_reader *impl_from_IWMReaderStreamClock(IWMReaderStreamClock *iface)
{
    return CONTAINING_RECORD(iface, struct async_reader, IWMReaderStreamClock_iface);
}

static HRESULT WINAPI readclock_QueryInterface(IWMReaderStreamClock *iface, REFIID iid, void **out)
{
    struct async_reader *reader = impl_from_IWMReaderStreamClock(iface);
    return IWMReader_QueryInterface(&reader->IWMReader_iface, iid, out);
}

static ULONG WINAPI readclock_AddRef(IWMReaderStreamClock *iface)
{
    struct async_reader *reader = impl_from_IWMReaderStreamClock(iface);
    return IWMReader_AddRef(&reader->IWMReader_iface);
}

static ULONG WINAPI readclock_Release(IWMReaderStreamClock *iface)
{
    struct async_reader *reader = impl_from_IWMReaderStreamClock(iface);
    return IWMReader_Release(&reader->IWMReader_iface);
}

static HRESULT WINAPI readclock_GetTime(IWMReaderStreamClock *iface, QWORD *now)
{
    struct async_reader *reader = impl_from_IWMReaderStreamClock(iface);
    TRACE("reader %p, now %p.\n", reader, now);

    if (!now)
        return E_INVALIDARG;

    EnterCriticalSection(&reader->callback_cs);
    *now = async_reader_get_stream_time(reader);
    LeaveCriticalSection(&reader->callback_cs);
    return S_OK;
}

static HRESULT WINAPI readclock_SetTimer(IWMReaderStreamClock *iface, QWORD when, void *param, DWORD *id)
{
    struct async_reader *reader = impl_from_IWMReaderStreamClock(iface);
    struct stream_timer *timer;

    TRACE("reader %p, when %s, param %p, id %p.\n", reader, debugstr_time(when), param, id);

    if (!id)
        return E_INVALIDARG;
    if (!(timer = calloc(1, sizeof(*timer))))
        return E_OUTOFMEMORY;
    timer->time = when;
    timer->param = param;

    EnterCriticalSection(&reader->callback_cs);
    *id = timer->id = reader->next_timer_id++;
    list_add_tail(&reader->timers, &timer->entry);
    LeaveCriticalSection(&reader->callback_cs);
    WakeConditionVariable(&reader->callback_cv);
    return S_OK;
}

static HRESULT WINAPI readclock_KillTimer(IWMReaderStreamClock *iface, DWORD id)
{
    struct async_reader *reader = impl_from_IWMReaderStreamClock(iface);
    struct stream_timer *timer;
    HRESULT hr = E_INVALIDARG;

    TRACE("reader %p, id %lu.\n", reader, id);

    EnterCriticalSection(&reader->callback_cs);
    LIST_FOR_EACH_ENTRY(timer, &reader->timers, struct stream_timer, entry)
    {
        if (timer->id == id)
        {
            list_remove(&timer->entry);
            free(timer);
            hr = S_OK;
            break;
        }
    }
    LeaveCriticalSection(&reader->callback_cs);
    return hr;
}

static const IWMReaderStreamClockVtbl WMReaderStreamClockVtbl =
{
    readclock_QueryInterface,
    readclock_AddRef,
    readclock_Release,
    readclock_GetTime,
    readclock_SetTimer,
    readclock_KillTimer
};

#ifdef __LIBERNT__
static struct async_reader *impl_from_reader_owner(struct reader_owner *iface)
{
    return CONTAINING_RECORD(iface, struct async_reader, reader_owner_iface);
}

static HRESULT WINAPI reader_owner_QueryInterface(struct reader_owner *iface, REFIID iid, void **out)
{
    struct async_reader *reader = impl_from_reader_owner(iface);
    return IWMReader_QueryInterface(&reader->IWMReader_iface, iid, out);
}

static ULONG WINAPI reader_owner_AddRef(struct reader_owner *iface)
{
    struct async_reader *reader = impl_from_reader_owner(iface);
    return IWMReader_AddRef(&reader->IWMReader_iface);
}

static ULONG WINAPI reader_owner_Release(struct reader_owner *iface)
{
    struct async_reader *reader = impl_from_reader_owner(iface);
    return IWMReader_Release(&reader->IWMReader_iface);
}

static HRESULT WINAPI reader_owner_SetOwner(struct reader_owner *iface, IUnknown *owner)
{
    struct async_reader *reader = impl_from_reader_owner(iface);
    IWMSecureChannel *channel;
    HRESULT hr;

    TRACE("reader %p, owner %p.\n", reader, owner);

    if (!owner)
        return E_POINTER;

    /* Windows checks the certificates of the application here, and connects the channel, before it
     * opens protected files for it. This reader does not open protected files for anyone, so there
     * is nothing to unlock and the channel stays unconnected. */
    if (FAILED(hr = IUnknown_QueryInterface(owner, &IID_IWMSecureChannel, (void **)&channel)))
        return hr;
    IWMSecureChannel_Release(channel);
    return S_OK;
}

static const struct reader_owner_vtbl reader_owner_vtbl =
{
    reader_owner_QueryInterface,
    reader_owner_AddRef,
    reader_owner_Release,
    reader_owner_SetOwner,
};
#endif

static struct async_reader *impl_from_IWMReaderTypeNegotiation(IWMReaderTypeNegotiation *iface)
{
    return CONTAINING_RECORD(iface, struct async_reader, IWMReaderTypeNegotiation_iface);
}

static HRESULT WINAPI negotiation_QueryInterface(IWMReaderTypeNegotiation *iface, REFIID iid, void **out)
{
    struct async_reader *reader = impl_from_IWMReaderTypeNegotiation(iface);
    return IWMReader_QueryInterface(&reader->IWMReader_iface, iid, out);
}

static ULONG WINAPI negotiation_AddRef(IWMReaderTypeNegotiation *iface)
{
    struct async_reader *reader = impl_from_IWMReaderTypeNegotiation(iface);
    return IWMReader_AddRef(&reader->IWMReader_iface);
}

static ULONG WINAPI negotiation_Release(IWMReaderTypeNegotiation *iface)
{
    struct async_reader *reader = impl_from_IWMReaderTypeNegotiation(iface);
    return IWMReader_Release(&reader->IWMReader_iface);
}

static HRESULT WINAPI negotiation_TryOutputProps(IWMReaderTypeNegotiation *iface, DWORD output, IWMOutputMediaProps *props)
{
    struct async_reader *reader = impl_from_IWMReaderTypeNegotiation(iface);

    TRACE("reader %p, output %lu, props %p.\n", reader, output, props);

    return winegstreamer_try_output_props(reader->reader, output, props);
}

static const IWMReaderTypeNegotiationVtbl WMReaderTypeNegotiationVtbl =
{
    negotiation_QueryInterface,
    negotiation_AddRef,
    negotiation_Release,
    negotiation_TryOutputProps
};

static struct async_reader *impl_from_IReferenceClock(IReferenceClock *iface)
{
    return CONTAINING_RECORD(iface, struct async_reader, IReferenceClock_iface);
}

static HRESULT WINAPI refclock_QueryInterface(IReferenceClock *iface, REFIID iid, void **out)
{
    struct async_reader *reader = impl_from_IReferenceClock(iface);
    return IWMReader_QueryInterface(&reader->IWMReader_iface, iid, out);
}

static ULONG WINAPI refclock_AddRef(IReferenceClock *iface)
{
    struct async_reader *reader = impl_from_IReferenceClock(iface);
    return IWMReader_AddRef(&reader->IWMReader_iface);
}

static ULONG WINAPI refclock_Release(IReferenceClock *iface)
{
    struct async_reader *reader = impl_from_IReferenceClock(iface);
    return IWMReader_Release(&reader->IWMReader_iface);
}

static HRESULT WINAPI refclock_GetTime(IReferenceClock *iface, REFERENCE_TIME *time)
{
    struct async_reader *reader = impl_from_IReferenceClock(iface);
    TRACE("reader %p, time %p.\n", reader, time);

    if (!time)
        return E_POINTER;
    *time = get_current_time(reader);
    return S_OK;
}

static void WINAPI advise_callback(void *context, BOOLEAN fired)
{
    struct advise *advise = context;

    SetEvent(advise->event);
    InterlockedExchange(&advise->fired, TRUE);
}

static HRESULT WINAPI refclock_AdviseTime(IReferenceClock *iface, REFERENCE_TIME basetime,
        REFERENCE_TIME streamtime, HEVENT event, DWORD_PTR *cookie)
{
    struct async_reader *reader = impl_from_IReferenceClock(iface);
    REFERENCE_TIME delay = basetime + streamtime - get_current_time(reader);
    struct advise *advise;
    HRESULT hr = S_OK;

    TRACE("reader %p, basetime %s, streamtime %s, event %#Ix, cookie %p.\n",
            reader, debugstr_time(basetime), debugstr_time(streamtime), event, cookie);

    if (!event || !cookie)
        return E_INVALIDARG;
    if (!(advise = calloc(1, sizeof(*advise))))
        return E_OUTOFMEMORY;
    advise->event = (HANDLE)event;

    EnterCriticalSection(&reader->callback_cs);
    async_reader_clear_advises(reader, true);
    if (CreateTimerQueueTimer(&advise->timer, NULL, advise_callback, advise,
            delay > 0 ? min((delay + 9999) / 10000, MAXLONG) : 0, 0, WT_EXECUTEONLYONCE | WT_EXECUTEINTIMERTHREAD))
    {
        *cookie = advise->cookie = ++reader->next_advise_cookie;
        list_add_tail(&reader->advises, &advise->entry);
    }
    else
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        free(advise);
    }
    LeaveCriticalSection(&reader->callback_cs);
    return hr;
}

static HRESULT WINAPI refclock_AdvisePeriodic(IReferenceClock *iface, REFERENCE_TIME starttime,
        REFERENCE_TIME period, HSEMAPHORE semaphore, DWORD_PTR *cookie)
{
    struct async_reader *reader = impl_from_IReferenceClock(iface);
    TRACE("reader %p, starttime %s, period %s, semaphore %#Ix, cookie %p.\n",
            reader, debugstr_time(starttime), debugstr_time(period), semaphore, cookie);

    /* Native does not implement this either */
    return E_NOTIMPL;
}

static HRESULT WINAPI refclock_Unadvise(IReferenceClock *iface, DWORD_PTR cookie)
{
    struct async_reader *reader = impl_from_IReferenceClock(iface);
    struct advise *advise;
    HRESULT hr = cookie ? E_FAIL : S_OK;

    TRACE("reader %p, cookie %Iu.\n", reader, cookie);

    EnterCriticalSection(&reader->callback_cs);
    LIST_FOR_EACH_ENTRY(advise, &reader->advises, struct advise, entry)
    {
        if (advise->cookie == cookie)
        {
            list_remove(&advise->entry);
            DeleteTimerQueueTimer(NULL, advise->timer, INVALID_HANDLE_VALUE);
            free(advise);
            hr = S_OK;
            break;
        }
    }
    LeaveCriticalSection(&reader->callback_cs);
    return hr;
}

static const IReferenceClockVtbl ReferenceClockVtbl =
{
    refclock_QueryInterface,
    refclock_AddRef,
    refclock_Release,
    refclock_GetTime,
    refclock_AdviseTime,
    refclock_AdvisePeriodic,
    refclock_Unadvise
};

static HRESULT WINAPI async_reader_create(IWMReader **reader)
{
    struct async_reader *object;
    unsigned int i;
    HRESULT hr;

    TRACE("reader %p.\n", reader);

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;

    object->IReferenceClock_iface.lpVtbl = &ReferenceClockVtbl;
    object->IWMReader_iface.lpVtbl = &WMReaderVtbl;
    object->IWMReaderAdvanced6_iface.lpVtbl = &WMReaderAdvanced6Vtbl;
    object->IWMReaderAccelerator_iface.lpVtbl = &WMReaderAcceleratorVtbl;
    object->IWMReaderNetworkConfig2_iface.lpVtbl = &WMReaderNetworkConfig2Vtbl;
    object->IWMReaderStreamClock_iface.lpVtbl = &WMReaderStreamClockVtbl;
    object->IWMReaderTypeNegotiation_iface.lpVtbl = &WMReaderTypeNegotiationVtbl;
#ifdef __LIBERNT__
    object->reader_owner_iface.lpVtbl = &reader_owner_vtbl;
#endif
    object->refcount = 1;

    if (FAILED(hr = winegstreamer_create_wm_sync_reader((IUnknown *)&object->IWMReader_iface,
            (void **)&object->reader_inner)))
        goto failed;

    if (FAILED(hr = IUnknown_QueryInterface(object->reader_inner, &IID_IWMSyncReader2,
            (void **)&object->reader)))
        goto failed;
    IWMReader_Release(&object->IWMReader_iface);

    InitializeCriticalSectionEx(&object->cs, 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO);
    object->cs.DebugInfo->Spare[0] = (DWORD_PTR)(__FILE__ ": async_reader.cs");
    InitializeCriticalSectionEx(&object->callback_cs, 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO);
    object->callback_cs.DebugInfo->Spare[0] = (DWORD_PTR)(__FILE__ ": async_reader.callback_cs");
    InitializeCriticalSectionEx(&object->read_cs, 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO);
    object->read_cs.DebugInfo->Spare[0] = (DWORD_PTR)(__FILE__ ": async_reader.read_cs");

    network_config_init(&object->network);
    list_init(&object->timers);
    list_init(&object->advises);
    QueryPerformanceFrequency(&object->clock_frequency);
    list_init(&object->async_ops);
    for (i = 0; i < MAX_DELIVERY_OUTPUTS; ++i)
        list_init(&object->delivery[i].samples);

    TRACE("Created async reader %p.\n", object);
    *reader = &object->IWMReader_iface;
    return S_OK;

failed:
    if (object->reader_inner)
        IUnknown_Release(object->reader_inner);
    free(object);
    return hr;
}

HRESULT WINAPI WMCreateReader(IUnknown *reserved, DWORD rights, IWMReader **reader)
{
    TRACE("reserved %p, rights %#lx, reader %p.\n", reserved, rights, reader);

    return async_reader_create(reader);
}

HRESULT WINAPI WMCreateReaderPriv(IWMReader **reader)
{
    TRACE("reader %p.\n", reader);

    return async_reader_create(reader);
}
