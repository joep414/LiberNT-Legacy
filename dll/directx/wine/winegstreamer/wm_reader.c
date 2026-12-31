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

#include "gst_private.h"
#include "reactos/asf.h"
#include "initguid.h"
#include "wmsdk.h"

WINE_DEFAULT_DEBUG_CHANNEL(wmvcore);

#define OUTPUT_SETTING_AUDIO     0x1
#define OUTPUT_SETTING_VIDEO     0x2
#define OUTPUT_SETTING_ASYNC     0x4 /* Only valid for the asynchronous reader, which handles it */
#define OUTPUT_SETTING_READONLY  0x8

/* TODO: only the names and values are checked, the settings do not change the output */
static const struct
{
    const WCHAR *name;
    WMT_ATTR_DATATYPE type;
    DWORD flags;
    DWORD default_value;
    HRESULT get_hr;
}
output_settings[] =
{
    {L"AllowInterlacedOutput",    WMT_TYPE_BOOL,  OUTPUT_SETTING_VIDEO, FALSE, S_OK},
    {L"DedicatedDeliveryThread",  WMT_TYPE_BOOL,  OUTPUT_SETTING_ASYNC, FALSE, S_OK},
    {L"DeliverOnReceive",         WMT_TYPE_BOOL,  OUTPUT_SETTING_AUDIO | OUTPUT_SETTING_VIDEO, FALSE, S_OK},
    {L"DynamicRangeControl",      WMT_TYPE_DWORD, OUTPUT_SETTING_AUDIO, ~0u, S_OK},
    {L"EarlyDataDelivery",        WMT_TYPE_DWORD, OUTPUT_SETTING_AUDIO | OUTPUT_SETTING_VIDEO, 0, S_OK},
    {L"EnableDiscreteOutput",     WMT_TYPE_BOOL,  OUTPUT_SETTING_AUDIO, FALSE, S_OK},
    {L"EnableFrameInterpolation", WMT_TYPE_BOOL,  OUTPUT_SETTING_VIDEO, FALSE, S_OK},
    {L"EnableWMAProSPDIFOutput",  WMT_TYPE_BOOL,  OUTPUT_SETTING_AUDIO, FALSE, E_INVALIDARG},
    {L"JustInTimeDecode",         WMT_TYPE_BOOL,  OUTPUT_SETTING_ASYNC, FALSE, S_OK},
    {L"NeedsPreviousSample",      WMT_TYPE_BOOL,  OUTPUT_SETTING_VIDEO | OUTPUT_SETTING_READONLY, FALSE, NS_E_INVALID_REQUEST},
    {L"SingleOutputBuffer",       WMT_TYPE_BOOL,  OUTPUT_SETTING_ASYNC, FALSE, S_OK},
    {L"SoftwareScaling",          WMT_TYPE_BOOL,  OUTPUT_SETTING_VIDEO, TRUE, S_OK},
    {L"SpeakerConfig",            WMT_TYPE_DWORD, OUTPUT_SETTING_AUDIO, ~0u, S_OK},
    {L"StreamLanguage",           WMT_TYPE_WORD,  OUTPUT_SETTING_AUDIO | OUTPUT_SETTING_VIDEO, 0, NS_E_INVALID_REQUEST},
    {L"VideoSampleDurations",     WMT_TYPE_BOOL,  OUTPUT_SETTING_VIDEO, FALSE, S_OK},
};

struct wm_stream
{
    struct wm_reader *reader;
    wg_parser_stream_t wg_stream;
    struct wg_format format;
    WMT_STREAM_SELECTION selection;
    WORD index;
    DWORD output;
    bool eos;
    bool read_compressed;

    struct wg_parser_buffer current_buffer;
    DWORD current_buffer_offset;

    DWORD settings[ARRAY_SIZE(output_settings)];

    IWMReaderAllocatorEx *output_allocator;
    IWMReaderAllocatorEx *stream_allocator;
};

struct wm_reader
{
    IUnknown IUnknown_inner;
    IWMSyncReader2 IWMSyncReader2_iface;
    IWMHeaderInfo3 IWMHeaderInfo3_iface;
    IWMLanguageList IWMLanguageList_iface;
    IWMPacketSize2 IWMPacketSize2_iface;
    IWMProfile3 IWMProfile3_iface;
    IWMReaderPlaylistBurn IWMReaderPlaylistBurn_iface;
    IWMReaderTimecode IWMReaderTimecode_iface;
    IUnknown *outer;
    LONG refcount;

    /* Held by whatever reads samples or changes how they are read, before cs. */
    CRITICAL_SECTION stream_cs;
    /* Guards the state. It is not held while a sample is decoded or allocated: the application may
     * wait there until it has used another sample, and still ask for the state on another thread. */
    CRITICAL_SECTION cs;
    CRITICAL_SECTION shutdown_cs;
    QWORD start_time;
    QWORD file_size;

    WCHAR *filename;
    IStream *source_stream;
    HANDLE file;
    HANDLE read_thread;
    HANDLE read_sem;
    bool read_thread_shutdown;
    wg_parser_t wg_parser;

    struct wm_stream *streams;
    WORD stream_count;
};

static void wm_reader_lock_stream(struct wm_reader *reader)
{
    EnterCriticalSection(&reader->stream_cs);
    EnterCriticalSection(&reader->cs);
}

static void wm_reader_unlock_stream(struct wm_reader *reader)
{
    LeaveCriticalSection(&reader->cs);
    LeaveCriticalSection(&reader->stream_cs);
}

static struct wm_stream *get_stream_by_output_number(struct wm_reader *reader, DWORD output)
{
    WORD i;

    for (i = 0; i < reader->stream_count; ++i)
    {
        if (reader->streams[i].output == output)
            return &reader->streams[i];
    }
    WARN("Invalid output number %lu.\n", output);
    return NULL;
}

static HRESULT get_connection_name(WORD stream_number, WCHAR *name, WORD *len)
{
    WCHAR buffer[6];
    WORD size;

    if (!len)
        return E_INVALIDARG;

    /* FIXME: the name is the stream number; connection names stored in the ASF header are not read. */
    size = swprintf(buffer, ARRAY_SIZE(buffer), L"%u", stream_number) + 1;
    assert(size > 1 && size <= ARRAY_SIZE(buffer));

    if (!name)
    {
        *len = size;
        return S_OK;
    }
    if (*len < size)
    {
        *len = size;
        return ASF_E_BUFFERTOOSMALL;
    }
    memcpy(name, buffer, size * sizeof(WCHAR));
    *len = size;
    return S_OK;
}

struct output_props
{
    IWMOutputMediaProps IWMOutputMediaProps_iface;
    LONG refcount;

    AM_MEDIA_TYPE mt;
    WORD stream_number;
};

static inline struct output_props *impl_from_IWMOutputMediaProps(IWMOutputMediaProps *iface)
{
    return CONTAINING_RECORD(iface, struct output_props, IWMOutputMediaProps_iface);
}

static HRESULT WINAPI output_props_QueryInterface(IWMOutputMediaProps *iface, REFIID iid, void **out)
{
    struct output_props *props = impl_from_IWMOutputMediaProps(iface);

    TRACE("props %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IWMOutputMediaProps))
        *out = &props->IWMOutputMediaProps_iface;
    else
    {
        *out = NULL;
        WARN("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
        return E_NOINTERFACE;
    }

    IUnknown_AddRef((IUnknown *)*out);
    return S_OK;
}

static ULONG WINAPI output_props_AddRef(IWMOutputMediaProps *iface)
{
    struct output_props *props = impl_from_IWMOutputMediaProps(iface);
    ULONG refcount = InterlockedIncrement(&props->refcount);

    TRACE("%p increasing refcount to %lu.\n", props, refcount);

    return refcount;
}

static ULONG WINAPI output_props_Release(IWMOutputMediaProps *iface)
{
    struct output_props *props = impl_from_IWMOutputMediaProps(iface);
    ULONG refcount = InterlockedDecrement(&props->refcount);

    TRACE("%p decreasing refcount to %lu.\n", props, refcount);

    if (!refcount)
        free(props);

    return refcount;
}

static HRESULT WINAPI output_props_GetType(IWMOutputMediaProps *iface, GUID *major_type)
{
    const struct output_props *props = impl_from_IWMOutputMediaProps(iface);

    TRACE("iface %p, major_type %p.\n", iface, major_type);

    *major_type = props->mt.majortype;
    return S_OK;
}

static HRESULT WINAPI output_props_GetMediaType(IWMOutputMediaProps *iface, WM_MEDIA_TYPE *mt, DWORD *size)
{
    const struct output_props *props = impl_from_IWMOutputMediaProps(iface);
    const DWORD req_size = *size;

    TRACE("iface %p, mt %p, size %p.\n", iface, mt, size);

    *size = sizeof(*mt) + props->mt.cbFormat;
    if (!mt)
        return S_OK;
    if (req_size < *size)
        return ASF_E_BUFFERTOOSMALL;

    strmbase_dump_media_type(&props->mt);

    memcpy(mt, &props->mt, sizeof(*mt));
    memcpy(mt + 1, props->mt.pbFormat, props->mt.cbFormat);
    mt->pbFormat = (BYTE *)(mt + 1);
    return S_OK;
}

static HRESULT WINAPI output_props_SetMediaType(IWMOutputMediaProps *iface, WM_MEDIA_TYPE *mt)
{
    const struct output_props *props = impl_from_IWMOutputMediaProps(iface);

    TRACE("iface %p, mt %p.\n", iface, mt);

    if (!mt)
        return E_POINTER;

    if (!IsEqualGUID(&props->mt.majortype, &mt->majortype))
        return E_FAIL;

    FreeMediaType((AM_MEDIA_TYPE *)&props->mt);
    return CopyMediaType((AM_MEDIA_TYPE *)&props->mt, (AM_MEDIA_TYPE *)mt);
}

static HRESULT WINAPI output_props_GetStreamGroupName(IWMOutputMediaProps *iface, WCHAR *name, WORD *len)
{
    FIXME("iface %p, name %p, len %p, stub!\n", iface, name, len);
    return E_NOTIMPL;
}

static HRESULT WINAPI output_props_GetConnectionName(IWMOutputMediaProps *iface, WCHAR *name, WORD *len)
{
    struct output_props *props = impl_from_IWMOutputMediaProps(iface);

    TRACE("iface %p, name %p, len %p.\n", iface, name, len);

    return get_connection_name(props->stream_number, name, len);
}

static const struct IWMOutputMediaPropsVtbl output_props_vtbl =
{
    output_props_QueryInterface,
    output_props_AddRef,
    output_props_Release,
    output_props_GetType,
    output_props_GetMediaType,
    output_props_SetMediaType,
    output_props_GetStreamGroupName,
    output_props_GetConnectionName,
};

static struct output_props *unsafe_impl_from_IWMOutputMediaProps(IWMOutputMediaProps *iface)
{
    if (!iface)
        return NULL;
    assert(iface->lpVtbl == &output_props_vtbl);
    return impl_from_IWMOutputMediaProps(iface);
}

static IWMOutputMediaProps *output_props_create(const struct wg_format *format, WORD stream_number)
{
    struct output_props *object;

    assert(stream_number);

    if (!(object = calloc(1, sizeof(*object))))
        return NULL;
    object->IWMOutputMediaProps_iface.lpVtbl = &output_props_vtbl;
    object->refcount = 1;
    object->stream_number = stream_number;

    if (!amt_from_wg_format(&object->mt, format, true))
    {
        free(object);
        return NULL;
    }

    TRACE("Created output properties %p.\n", object);
    return &object->IWMOutputMediaProps_iface;
}

struct buffer
{
    INSSBuffer INSSBuffer_iface;
    LONG refcount;

    DWORD size, capacity;
    BYTE data[1];
};

static struct buffer *impl_from_INSSBuffer(INSSBuffer *iface)
{
    return CONTAINING_RECORD(iface, struct buffer, INSSBuffer_iface);
}

static HRESULT WINAPI buffer_QueryInterface(INSSBuffer *iface, REFIID iid, void **out)
{
    struct buffer *buffer = impl_from_INSSBuffer(iface);

    TRACE("buffer %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_INSSBuffer))
        *out = &buffer->INSSBuffer_iface;
    else
    {
        *out = NULL;
        WARN("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
        return E_NOINTERFACE;
    }

    IUnknown_AddRef((IUnknown *)*out);
    return S_OK;
}

static ULONG WINAPI buffer_AddRef(INSSBuffer *iface)
{
    struct buffer *buffer = impl_from_INSSBuffer(iface);
    ULONG refcount = InterlockedIncrement(&buffer->refcount);

    TRACE("%p increasing refcount to %lu.\n", buffer, refcount);

    return refcount;
}

static ULONG WINAPI buffer_Release(INSSBuffer *iface)
{
    struct buffer *buffer = impl_from_INSSBuffer(iface);
    ULONG refcount = InterlockedDecrement(&buffer->refcount);

    TRACE("%p decreasing refcount to %lu.\n", buffer, refcount);

    if (!refcount)
        free(buffer);

    return refcount;
}

static HRESULT WINAPI buffer_GetLength(INSSBuffer *iface, DWORD *size)
{
    FIXME("iface %p, size %p, stub!\n", iface, size);
    return E_NOTIMPL;
}

static HRESULT WINAPI buffer_SetLength(INSSBuffer *iface, DWORD size)
{
    struct buffer *buffer = impl_from_INSSBuffer(iface);

    TRACE("iface %p, size %lu.\n", buffer, size);

    if (size > buffer->capacity)
        return E_INVALIDARG;

    buffer->size = size;
    return S_OK;
}

static HRESULT WINAPI buffer_GetMaxLength(INSSBuffer *iface, DWORD *size)
{
    struct buffer *buffer = impl_from_INSSBuffer(iface);

    TRACE("buffer %p, size %p.\n", buffer, size);

    *size = buffer->capacity;
    return S_OK;
}

static HRESULT WINAPI buffer_GetBuffer(INSSBuffer *iface, BYTE **data)
{
    struct buffer *buffer = impl_from_INSSBuffer(iface);

    TRACE("buffer %p, data %p.\n", buffer, data);

    *data = buffer->data;
    return S_OK;
}

static HRESULT WINAPI buffer_GetBufferAndLength(INSSBuffer *iface, BYTE **data, DWORD *size)
{
    struct buffer *buffer = impl_from_INSSBuffer(iface);

    TRACE("buffer %p, data %p, size %p.\n", buffer, data, size);

    *size = buffer->size;
    *data = buffer->data;
    return S_OK;
}

static const INSSBufferVtbl buffer_vtbl =
{
    buffer_QueryInterface,
    buffer_AddRef,
    buffer_Release,
    buffer_GetLength,
    buffer_SetLength,
    buffer_GetMaxLength,
    buffer_GetBuffer,
    buffer_GetBufferAndLength,
};

struct stream_config
{
    IWMStreamConfig IWMStreamConfig_iface;
    IWMMediaProps IWMMediaProps_iface;
    LONG refcount;

    const struct wm_stream *stream;
};

static struct stream_config *impl_from_IWMStreamConfig(IWMStreamConfig *iface)
{
    return CONTAINING_RECORD(iface, struct stream_config, IWMStreamConfig_iface);
}

static HRESULT WINAPI stream_config_QueryInterface(IWMStreamConfig *iface, REFIID iid, void **out)
{
    struct stream_config *config = impl_from_IWMStreamConfig(iface);

    TRACE("config %p, iid %s, out %p.\n", config, debugstr_guid(iid), out);

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IWMStreamConfig))
        *out = &config->IWMStreamConfig_iface;
    else if (IsEqualGUID(iid, &IID_IWMMediaProps))
        *out = &config->IWMMediaProps_iface;
    else
    {
        *out = NULL;
        WARN("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
        return E_NOINTERFACE;
    }

    IUnknown_AddRef((IUnknown *)*out);
    return S_OK;
}

static ULONG WINAPI stream_config_AddRef(IWMStreamConfig *iface)
{
    struct stream_config *config = impl_from_IWMStreamConfig(iface);
    ULONG refcount = InterlockedIncrement(&config->refcount);

    TRACE("%p increasing refcount to %lu.\n", config, refcount);

    return refcount;
}

static ULONG WINAPI stream_config_Release(IWMStreamConfig *iface)
{
    struct stream_config *config = impl_from_IWMStreamConfig(iface);
    ULONG refcount = InterlockedDecrement(&config->refcount);

    TRACE("%p decreasing refcount to %lu.\n", config, refcount);

    if (!refcount)
    {
        IWMProfile3_Release(&config->stream->reader->IWMProfile3_iface);
        free(config);
    }

    return refcount;
}

static HRESULT WINAPI stream_config_GetStreamType(IWMStreamConfig *iface, GUID *type)
{
    struct stream_config *config = impl_from_IWMStreamConfig(iface);
    struct wm_reader *reader = config->stream->reader;
    AM_MEDIA_TYPE mt;

    TRACE("config %p, type %p.\n", config, type);

    EnterCriticalSection(&reader->cs);

    if (!amt_from_wg_format(&mt, &config->stream->format, true))
    {
        LeaveCriticalSection(&reader->cs);
        return E_OUTOFMEMORY;
    }

    *type = mt.majortype;
    FreeMediaType(&mt);

    LeaveCriticalSection(&reader->cs);

    return S_OK;
}

static HRESULT WINAPI stream_config_GetStreamNumber(IWMStreamConfig *iface, WORD *number)
{
    struct stream_config *config = impl_from_IWMStreamConfig(iface);

    TRACE("config %p, number %p.\n", config, number);

    *number = config->stream->index + 1;
    return S_OK;
}

static HRESULT WINAPI stream_config_SetStreamNumber(IWMStreamConfig *iface, WORD number)
{
    FIXME("iface %p, number %u, stub!\n", iface, number);
    return E_NOTIMPL;
}

static HRESULT WINAPI stream_config_GetStreamName(IWMStreamConfig *iface, WCHAR *name, WORD *len)
{
    FIXME("iface %p, name %p, len %p, stub!\n", iface, name, len);
    return E_NOTIMPL;
}

static HRESULT WINAPI stream_config_SetStreamName(IWMStreamConfig *iface, const WCHAR *name)
{
    FIXME("iface %p, name %s, stub!\n", iface, debugstr_w(name));
    return E_NOTIMPL;
}

static HRESULT WINAPI stream_config_GetConnectionName(IWMStreamConfig *iface, WCHAR *name, WORD *len)
{
    struct stream_config *config = impl_from_IWMStreamConfig(iface);

    TRACE("config %p, name %p, len %p.\n", config, name, len);

    return get_connection_name(config->stream->index + 1, name, len);
}

static HRESULT WINAPI stream_config_SetConnectionName(IWMStreamConfig *iface, const WCHAR *name)
{
    FIXME("iface %p, name %s, stub!\n", iface, debugstr_w(name));
    return E_NOTIMPL;
}

static HRESULT WINAPI stream_config_GetBitrate(IWMStreamConfig *iface, DWORD *bitrate)
{
    FIXME("iface %p, bitrate %p, stub!\n", iface, bitrate);
    return E_NOTIMPL;
}

static HRESULT WINAPI stream_config_SetBitrate(IWMStreamConfig *iface, DWORD bitrate)
{
    FIXME("iface %p, bitrate %lu, stub!\n", iface, bitrate);
    return E_NOTIMPL;
}

static HRESULT WINAPI stream_config_GetBufferWindow(IWMStreamConfig *iface, DWORD *window)
{
    FIXME("iface %p, window %p, stub!\n", iface, window);
    return E_NOTIMPL;
}

static HRESULT WINAPI stream_config_SetBufferWindow(IWMStreamConfig *iface, DWORD window)
{
    FIXME("iface %p, window %lu, stub!\n", iface, window);
    return E_NOTIMPL;
}

static const IWMStreamConfigVtbl stream_config_vtbl =
{
    stream_config_QueryInterface,
    stream_config_AddRef,
    stream_config_Release,
    stream_config_GetStreamType,
    stream_config_GetStreamNumber,
    stream_config_SetStreamNumber,
    stream_config_GetStreamName,
    stream_config_SetStreamName,
    stream_config_GetConnectionName,
    stream_config_SetConnectionName,
    stream_config_GetBitrate,
    stream_config_SetBitrate,
    stream_config_GetBufferWindow,
    stream_config_SetBufferWindow,
};

static struct stream_config *impl_from_IWMMediaProps(IWMMediaProps *iface)
{
    return CONTAINING_RECORD(iface, struct stream_config, IWMMediaProps_iface);
}

static HRESULT WINAPI stream_props_QueryInterface(IWMMediaProps *iface, REFIID iid, void **out)
{
    struct stream_config *config = impl_from_IWMMediaProps(iface);
    return IWMStreamConfig_QueryInterface(&config->IWMStreamConfig_iface, iid, out);
}

static ULONG WINAPI stream_props_AddRef(IWMMediaProps *iface)
{
    struct stream_config *config = impl_from_IWMMediaProps(iface);
    return IWMStreamConfig_AddRef(&config->IWMStreamConfig_iface);
}

static ULONG WINAPI stream_props_Release(IWMMediaProps *iface)
{
    struct stream_config *config = impl_from_IWMMediaProps(iface);
    return IWMStreamConfig_Release(&config->IWMStreamConfig_iface);
}

static HRESULT WINAPI stream_props_GetType(IWMMediaProps *iface, GUID *major_type)
{
    FIXME("iface %p, major_type %p, stub!\n", iface, major_type);
    return E_NOTIMPL;
}

static HRESULT WINAPI stream_props_GetMediaType(IWMMediaProps *iface, WM_MEDIA_TYPE *mt, DWORD *size)
{
    struct stream_config *config = impl_from_IWMMediaProps(iface);
    const struct wg_format *format;
    struct wg_format codec_format;
    const DWORD req_size = *size;
    AM_MEDIA_TYPE stream_mt;

    TRACE("iface %p, mt %p, size %p.\n", iface, mt, size);

    wg_parser_stream_get_codec_format(config->stream->wg_stream, &codec_format);
    format = (codec_format.major_type != WG_MAJOR_TYPE_UNKNOWN) ? &codec_format : &config->stream->format;
    if (!amt_from_wg_format(&stream_mt, format, true))
        return E_OUTOFMEMORY;

    *size = sizeof(stream_mt) + stream_mt.cbFormat;
    if (mt && req_size >= *size)
    {
        strmbase_dump_media_type(&stream_mt);

        memcpy(mt, &stream_mt, sizeof(*mt));
        memcpy(mt + 1, stream_mt.pbFormat, stream_mt.cbFormat);
        mt->pbFormat = (BYTE *)(mt + 1);
    }
    FreeMediaType(&stream_mt);

    if (mt && req_size < *size)
        return ASF_E_BUFFERTOOSMALL;
    return S_OK;
}

static HRESULT WINAPI stream_props_SetMediaType(IWMMediaProps *iface, WM_MEDIA_TYPE *mt)
{
    FIXME("iface %p, mt %p, stub!\n", iface, mt);
    return E_NOTIMPL;
}

static const IWMMediaPropsVtbl stream_props_vtbl =
{
    stream_props_QueryInterface,
    stream_props_AddRef,
    stream_props_Release,
    stream_props_GetType,
    stream_props_GetMediaType,
    stream_props_SetMediaType,
};

static DWORD CALLBACK read_thread(void *arg)
{
    struct wm_reader *reader = arg;
    IStream *stream = reader->source_stream;
    HANDLE file = reader->file;
    size_t buffer_size = 4096;
    uint64_t file_size = reader->file_size;
    void *data;

    if (!(data = malloc(buffer_size)))
        return 0;

    TRACE("Starting read thread for reader %p.\n", reader);

    while (true)
    {
        LARGE_INTEGER large_offset;
        uint64_t offset;
        ULONG ret_size;
        uint32_t size;
        HRESULT hr;

        EnterCriticalSection(&reader->shutdown_cs);
        if (reader->read_thread_shutdown)
        {
            LeaveCriticalSection(&reader->shutdown_cs);
            break;
        }
        LeaveCriticalSection(&reader->shutdown_cs);

        if (!wg_parser_get_next_read_offset(reader->wg_parser, &offset, &size))
            continue;

        if (offset >= file_size)
            size = 0;
        else if (offset + size >= file_size)
            size = file_size - offset;

        if (!size)
        {
            wg_parser_push_data(reader->wg_parser, data, 0);
            continue;
        }

        if (!array_reserve(&data, &buffer_size, size, 1))
        {
            free(data);
            return 0;
        }

        ret_size = 0;
        hr = S_OK;
        large_offset.QuadPart = offset;

        WaitForSingleObject(reader->read_sem, INFINITE);
        if (file)
        {
            if (!SetFilePointerEx(file, large_offset, NULL, FILE_BEGIN)
                    || !ReadFile(file, data, size, &ret_size, NULL))
            {
                ERR("Failed to read %u bytes at offset %I64u, error %lu.\n", size, offset, GetLastError());
                wg_parser_push_data(reader->wg_parser, NULL, 0);
                hr = E_FAIL;
            }
        }
        else
        {
            if (SUCCEEDED(hr = IStream_Seek(stream, large_offset, STREAM_SEEK_SET, NULL)))
                hr = IStream_Read(stream, data, size, &ret_size);
            if (FAILED(hr))
            {
                ERR("Failed to read %u bytes at offset %I64u, hr %#lx.\n", size, offset, hr);
                wg_parser_push_data(reader->wg_parser, NULL, 0);
            }
        }
        ReleaseSemaphore(reader->read_sem, 1, NULL);
        if (FAILED(hr)) continue;

        if (ret_size != size)
            ERR("Unexpected short read: requested %u bytes, got %lu.\n", size, ret_size);
        wg_parser_push_data(reader->wg_parser, data, ret_size);
    }

    free(data);
    TRACE("Reader is shutting down; exiting.\n");
    return 0;
}

static HRESULT wm_reader_read_data(void *context, uint64_t offset, uint32_t size, void *data, uint32_t *ret_size)
{
    struct wm_reader *reader = context;
    LARGE_INTEGER large_offset;
    ULONG read_size = 0;
    HRESULT hr = S_OK;

    *ret_size = 0;
    if (offset >= reader->file_size)
        return S_OK;
    if (offset + size >= reader->file_size)
        size = reader->file_size - offset;

    large_offset.QuadPart = offset;
    if (reader->file)
    {
        if (!SetFilePointerEx(reader->file, large_offset, NULL, FILE_BEGIN)
                || !ReadFile(reader->file, data, size, &read_size, NULL))
        {
            ERR("Failed to read %u bytes at offset %I64u, error %lu.\n", size, offset, GetLastError());
            return E_FAIL;
        }
    }
    else
    {
        if (SUCCEEDED(hr = IStream_Seek(reader->source_stream, large_offset, STREAM_SEEK_SET, NULL)))
            hr = IStream_Read(reader->source_stream, data, size, &read_size);
        if (FAILED(hr))
        {
            ERR("Failed to read %u bytes at offset %I64u, hr %#lx.\n", size, offset, hr);
            return hr;
        }
    }

    if (read_size != size)
        ERR("Unexpected short read: requested %u bytes, got %lu.\n", size, read_size);
    *ret_size = read_size;
    return S_OK;
}

static struct wm_reader *impl_from_IWMProfile3(IWMProfile3 *iface)
{
    return CONTAINING_RECORD(iface, struct wm_reader, IWMProfile3_iface);
}

static HRESULT WINAPI profile_QueryInterface(IWMProfile3 *iface, REFIID iid, void **out)
{
    struct wm_reader *reader = impl_from_IWMProfile3(iface);
    return IUnknown_QueryInterface(reader->outer, iid, out);
}

static ULONG WINAPI profile_AddRef(IWMProfile3 *iface)
{
    struct wm_reader *reader = impl_from_IWMProfile3(iface);
    return IUnknown_AddRef(reader->outer);
}

static ULONG WINAPI profile_Release(IWMProfile3 *iface)
{
    struct wm_reader *reader = impl_from_IWMProfile3(iface);
    return IUnknown_Release(reader->outer);
}

static HRESULT WINAPI profile_GetVersion(IWMProfile3 *iface, WMT_VERSION *version)
{
    FIXME("iface %p, version %p, stub!\n", iface, version);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_GetName(IWMProfile3 *iface, WCHAR *name, DWORD *length)
{
    FIXME("iface %p, name %p, length %p, stub!\n", iface, name, length);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_SetName(IWMProfile3 *iface, const WCHAR *name)
{
    FIXME("iface %p, name %s, stub!\n", iface, debugstr_w(name));
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_GetDescription(IWMProfile3 *iface, WCHAR *description, DWORD *length)
{
    FIXME("iface %p, description %p, length %p, stub!\n", iface, description, length);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_SetDescription(IWMProfile3 *iface, const WCHAR *description)
{
    FIXME("iface %p, description %s, stub!\n", iface, debugstr_w(description));
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_GetStreamCount(IWMProfile3 *iface, DWORD *count)
{
    struct wm_reader *reader = impl_from_IWMProfile3(iface);

    TRACE("reader %p, count %p.\n", reader, count);

    if (!count)
        return E_INVALIDARG;

    EnterCriticalSection(&reader->cs);
    *count = reader->stream_count;
    LeaveCriticalSection(&reader->cs);
    return S_OK;
}

static HRESULT WINAPI profile_GetStream(IWMProfile3 *iface, DWORD index, IWMStreamConfig **config)
{
    struct wm_reader *reader = impl_from_IWMProfile3(iface);
    struct stream_config *object;

    TRACE("reader %p, index %lu, config %p.\n", reader, index, config);

    EnterCriticalSection(&reader->cs);

    if (index >= reader->stream_count)
    {
        LeaveCriticalSection(&reader->cs);
        WARN("Index %lu exceeds stream count %u; returning E_INVALIDARG.\n", index, reader->stream_count);
        return E_INVALIDARG;
    }

    if (!(object = calloc(1, sizeof(*object))))
    {
        LeaveCriticalSection(&reader->cs);
        return E_OUTOFMEMORY;
    }

    object->IWMStreamConfig_iface.lpVtbl = &stream_config_vtbl;
    object->IWMMediaProps_iface.lpVtbl = &stream_props_vtbl;
    object->refcount = 1;
    object->stream = &reader->streams[index];
    IWMProfile3_AddRef(&reader->IWMProfile3_iface);

    LeaveCriticalSection(&reader->cs);

    TRACE("Created stream config %p.\n", object);
    *config = &object->IWMStreamConfig_iface;
    return S_OK;
}

static HRESULT WINAPI profile_GetStreamByNumber(IWMProfile3 *iface, WORD stream_number, IWMStreamConfig **config)
{
    HRESULT hr;

    TRACE("iface %p, stream_number %u, config %p.\n", iface, stream_number, config);

    if (!stream_number)
        return NS_E_NO_STREAM;

    hr = profile_GetStream(iface, stream_number - 1, config);
    if (hr == E_INVALIDARG)
        hr = NS_E_NO_STREAM;

    return hr;
}

static HRESULT WINAPI profile_RemoveStream(IWMProfile3 *iface, IWMStreamConfig *config)
{
    FIXME("iface %p, config %p, stub!\n", iface, config);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_RemoveStreamByNumber(IWMProfile3 *iface, WORD stream_number)
{
    FIXME("iface %p, stream_number %u, stub!\n", iface, stream_number);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_AddStream(IWMProfile3 *iface, IWMStreamConfig *config)
{
    FIXME("iface %p, config %p, stub!\n", iface, config);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_ReconfigStream(IWMProfile3 *iface, IWMStreamConfig *config)
{
    FIXME("iface %p, config %p, stub!\n", iface, config);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_CreateNewStream(IWMProfile3 *iface, REFGUID type, IWMStreamConfig **config)
{
    FIXME("iface %p, type %s, config %p, stub!\n", iface, debugstr_guid(type), config);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_GetMutualExclusionCount(IWMProfile3 *iface, DWORD *count)
{
    FIXME("iface %p, count %p, stub!\n", iface, count);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_GetMutualExclusion(IWMProfile3 *iface, DWORD index, IWMMutualExclusion **excl)
{
    FIXME("iface %p, index %lu, excl %p, stub!\n", iface, index, excl);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_RemoveMutualExclusion(IWMProfile3 *iface, IWMMutualExclusion *excl)
{
    FIXME("iface %p, excl %p, stub!\n", iface, excl);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_AddMutualExclusion(IWMProfile3 *iface, IWMMutualExclusion *excl)
{
    FIXME("iface %p, excl %p, stub!\n", iface, excl);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_CreateNewMutualExclusion(IWMProfile3 *iface, IWMMutualExclusion **excl)
{
    FIXME("iface %p, excl %p, stub!\n", iface, excl);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_GetProfileID(IWMProfile3 *iface, GUID *id)
{
    FIXME("iface %p, id %p, stub!\n", iface, id);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_GetStorageFormat(IWMProfile3 *iface, WMT_STORAGE_FORMAT *format)
{
    FIXME("iface %p, format %p, stub!\n", iface, format);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_SetStorageFormat(IWMProfile3 *iface, WMT_STORAGE_FORMAT format)
{
    FIXME("iface %p, format %#x, stub!\n", iface, format);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_GetBandwidthSharingCount(IWMProfile3 *iface, DWORD *count)
{
    FIXME("iface %p, count %p, stub!\n", iface, count);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_GetBandwidthSharing(IWMProfile3 *iface, DWORD index, IWMBandwidthSharing **sharing)
{
    FIXME("iface %p, index %lu, sharing %p, stub!\n", iface, index, sharing);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_RemoveBandwidthSharing( IWMProfile3 *iface, IWMBandwidthSharing *sharing)
{
    FIXME("iface %p, sharing %p, stub!\n", iface, sharing);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_AddBandwidthSharing(IWMProfile3 *iface, IWMBandwidthSharing *sharing)
{
    FIXME("iface %p, sharing %p, stub!\n", iface, sharing);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_CreateNewBandwidthSharing( IWMProfile3 *iface, IWMBandwidthSharing **sharing)
{
    FIXME("iface %p, sharing %p, stub!\n", iface, sharing);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_GetStreamPrioritization(IWMProfile3 *iface, IWMStreamPrioritization **stream)
{
    FIXME("iface %p, stream %p, stub!\n", iface, stream);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_SetStreamPrioritization(IWMProfile3 *iface, IWMStreamPrioritization *stream)
{
    FIXME("iface %p, stream %p, stub!\n", iface, stream);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_RemoveStreamPrioritization(IWMProfile3 *iface)
{
    FIXME("iface %p, stub!\n", iface);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_CreateNewStreamPrioritization(IWMProfile3 *iface, IWMStreamPrioritization **stream)
{
    FIXME("iface %p, stream %p, stub!\n", iface, stream);
    return E_NOTIMPL;
}

static HRESULT WINAPI profile_GetExpectedPacketCount(IWMProfile3 *iface, QWORD duration, QWORD *count)
{
    FIXME("iface %p, duration %s, count %p, stub!\n", iface, debugstr_time(duration), count);
    return E_NOTIMPL;
}

static const IWMProfile3Vtbl profile_vtbl =
{
    profile_QueryInterface,
    profile_AddRef,
    profile_Release,
    profile_GetVersion,
    profile_GetName,
    profile_SetName,
    profile_GetDescription,
    profile_SetDescription,
    profile_GetStreamCount,
    profile_GetStream,
    profile_GetStreamByNumber,
    profile_RemoveStream,
    profile_RemoveStreamByNumber,
    profile_AddStream,
    profile_ReconfigStream,
    profile_CreateNewStream,
    profile_GetMutualExclusionCount,
    profile_GetMutualExclusion,
    profile_RemoveMutualExclusion,
    profile_AddMutualExclusion,
    profile_CreateNewMutualExclusion,
    profile_GetProfileID,
    profile_GetStorageFormat,
    profile_SetStorageFormat,
    profile_GetBandwidthSharingCount,
    profile_GetBandwidthSharing,
    profile_RemoveBandwidthSharing,
    profile_AddBandwidthSharing,
    profile_CreateNewBandwidthSharing,
    profile_GetStreamPrioritization,
    profile_SetStreamPrioritization,
    profile_RemoveStreamPrioritization,
    profile_CreateNewStreamPrioritization,
    profile_GetExpectedPacketCount,
};

static struct wm_reader *impl_from_IWMHeaderInfo3(IWMHeaderInfo3 *iface)
{
    return CONTAINING_RECORD(iface, struct wm_reader, IWMHeaderInfo3_iface);
}

static HRESULT WINAPI header_info_QueryInterface(IWMHeaderInfo3 *iface, REFIID iid, void **out)
{
    struct wm_reader *reader = impl_from_IWMHeaderInfo3(iface);
    return IUnknown_QueryInterface(reader->outer, iid, out);
}

static ULONG WINAPI header_info_AddRef(IWMHeaderInfo3 *iface)
{
    struct wm_reader *reader = impl_from_IWMHeaderInfo3(iface);
    return IUnknown_AddRef(reader->outer);
}

static ULONG WINAPI header_info_Release(IWMHeaderInfo3 *iface)
{
    struct wm_reader *reader = impl_from_IWMHeaderInfo3(iface);
    return IUnknown_Release(reader->outer);
}

enum file_attribute
{
    FILE_ATTRIBUTE_DURATION,
    FILE_ATTRIBUTE_BITRATE,
    FILE_ATTRIBUTE_TRUE,
    FILE_ATTRIBUTE_FALSE,
    FILE_ATTRIBUTE_EMPTY_STRING,
    FILE_ATTRIBUTE_HAS_AUDIO,
    FILE_ATTRIBUTE_HAS_VIDEO,
    FILE_ATTRIBUTE_HAS_PICTURE,
    FILE_ATTRIBUTE_FILE_SIZE,
    FILE_ATTRIBUTE_CONTAINER_FORMAT,
};

/* The attributes of every file, in the order in which native enumerates them.
 * The attributes that are stored in the file, such as its title, follow. */
static const struct
{
    const WCHAR *name;
    WMT_ATTR_DATATYPE type;
    enum file_attribute attribute;
}
file_attributes[] =
{
    {L"Duration",               WMT_TYPE_QWORD,  FILE_ATTRIBUTE_DURATION},
    {L"Bitrate",                WMT_TYPE_DWORD,  FILE_ATTRIBUTE_BITRATE},
    {L"Seekable",               WMT_TYPE_BOOL,   FILE_ATTRIBUTE_TRUE},
    {L"Stridable",              WMT_TYPE_BOOL,   FILE_ATTRIBUTE_FALSE},
    {L"Broadcast",              WMT_TYPE_BOOL,   FILE_ATTRIBUTE_FALSE},
    {L"Is_Protected",           WMT_TYPE_BOOL,   FILE_ATTRIBUTE_FALSE},
    {L"Is_Trusted",             WMT_TYPE_BOOL,   FILE_ATTRIBUTE_FALSE},
    {L"Signature_Name",         WMT_TYPE_STRING, FILE_ATTRIBUTE_EMPTY_STRING},
    {L"HasAudio",               WMT_TYPE_BOOL,   FILE_ATTRIBUTE_HAS_AUDIO},
    {L"HasImage",               WMT_TYPE_BOOL,   FILE_ATTRIBUTE_FALSE},
    {L"HasScript",              WMT_TYPE_BOOL,   FILE_ATTRIBUTE_FALSE},
    {L"HasVideo",               WMT_TYPE_BOOL,   FILE_ATTRIBUTE_HAS_VIDEO},
    {L"CurrentBitrate",         WMT_TYPE_DWORD,  FILE_ATTRIBUTE_BITRATE},
    {L"OptimalBitrate",         WMT_TYPE_DWORD,  FILE_ATTRIBUTE_BITRATE},
    {L"HasAttachedImages",      WMT_TYPE_BOOL,   FILE_ATTRIBUTE_HAS_PICTURE},
    {L"Can_Skip_Backward",      WMT_TYPE_BOOL,   FILE_ATTRIBUTE_FALSE},
    {L"Can_Skip_Forward",       WMT_TYPE_BOOL,   FILE_ATTRIBUTE_FALSE},
    {L"FileSize",               WMT_TYPE_QWORD,  FILE_ATTRIBUTE_FILE_SIZE},
    {L"HasArbitraryDataStream", WMT_TYPE_BOOL,   FILE_ATTRIBUTE_FALSE},
    {L"HasFileTransferStream",  WMT_TYPE_BOOL,   FILE_ATTRIBUTE_FALSE},
    {L"WM/ContainerFormat",     WMT_TYPE_DWORD,  FILE_ATTRIBUTE_CONTAINER_FORMAT},
};

static bool wm_reader_has_stream_type(struct wm_reader *reader, wg_major_type type)
{
    WORD i;

    for (i = 0; i < reader->stream_count; ++i)
    {
        if (reader->streams[i].format.major_type == type)
            return true;
    }
    return false;
}

static bool wm_reader_has_picture(struct wm_reader *reader)
{
    const struct asf_attribute *stored;
    unsigned int i;

    /* Native does not look for the pictures of ASF files */
    if (!wg_parser_is_mp3(reader->wg_parser))
        return false;

    for (i = 0; (stored = wg_parser_get_attribute(reader->wg_parser, i)); ++i)
    {
        if (stored->layout == ASF_LAYOUT_PICTURE)
            return true;
    }
    return false;
}

/* Returns NULL when there is no such attribute. */
static const WCHAR *wm_reader_get_attribute_name(struct wm_reader *reader, unsigned int index, bool *hidden)
{
    const struct asf_attribute *stored;

    *hidden = false;
    if (index < ARRAY_SIZE(file_attributes))
        return file_attributes[index].name;
    if (!(stored = wg_parser_get_attribute(reader->wg_parser, index - ARRAY_SIZE(file_attributes))))
        return NULL;
    *hidden = stored->hidden;
    return stored->name;
}

static WORD wm_reader_get_attribute_count(struct wm_reader *reader, bool with_hidden)
{
    WORD count = 0;
    unsigned int i;
    bool hidden;

    for (i = 0; wm_reader_get_attribute_name(reader, i, &hidden); ++i)
    {
        if (with_hidden || !hidden)
            ++count;
    }
    return count;
}

static HRESULT wm_reader_get_attribute(struct wm_reader *reader, unsigned int index,
        WMT_ATTR_DATATYPE *type, BYTE *value, DWORD *size)
{
    const struct asf_attribute *stored = NULL;
    const DWORD capacity = *size;
    QWORD data = 0;

    if (index >= ARRAY_SIZE(file_attributes))
    {
        stored = wg_parser_get_attribute(reader->wg_parser, index - ARRAY_SIZE(file_attributes));
        *size = stored->size;
    }
    else if (file_attributes[index].type == WMT_TYPE_QWORD)
        *size = sizeof(QWORD);
    else if (file_attributes[index].type == WMT_TYPE_STRING)
        *size = sizeof(WCHAR);
    else
        *size = sizeof(DWORD);

    if (value && capacity < *size)
        return ASF_E_BUFFERTOOSMALL;
    *type = stored ? stored->type : file_attributes[index].type;
    if (!value)
        return S_OK;

    if (stored)
    {
        TRACE("Returning %s, %lu bytes.\n", debugstr_w(stored->name), stored->size);
        asf_copy_attribute(stored, value);
        return S_OK;
    }

    switch (file_attributes[index].attribute)
    {
        case FILE_ATTRIBUTE_DURATION:
            data = wg_parser_stream_get_duration(wg_parser_get_stream(reader->wg_parser, 0));
            break;
        case FILE_ATTRIBUTE_BITRATE:
            data = wg_parser_get_bitrate(reader->wg_parser);
            break;
        case FILE_ATTRIBUTE_TRUE:
            data = TRUE;
            break;
        case FILE_ATTRIBUTE_FALSE:
        case FILE_ATTRIBUTE_EMPTY_STRING:
            break;
        case FILE_ATTRIBUTE_HAS_AUDIO:
            data = wm_reader_has_stream_type(reader, WG_MAJOR_TYPE_AUDIO);
            break;
        case FILE_ATTRIBUTE_HAS_VIDEO:
            data = wm_reader_has_stream_type(reader, WG_MAJOR_TYPE_VIDEO);
            break;
        case FILE_ATTRIBUTE_HAS_PICTURE:
            data = wm_reader_has_picture(reader);
            break;
        case FILE_ATTRIBUTE_FILE_SIZE:
            data = reader->file_size;
            break;
        case FILE_ATTRIBUTE_CONTAINER_FORMAT:
            data = wg_parser_is_mp3(reader->wg_parser) ? WMT_Storage_Format_MP3 : WMT_Storage_Format_V1;
            break;
    }

    TRACE("Returning %s = %I64u.\n", debugstr_w(file_attributes[index].name), data);
    memcpy(value, &data, *size);
    return S_OK;
}

static HRESULT wm_reader_get_attribute_by_index(struct wm_reader *reader, bool with_hidden, WORD index,
        WCHAR *name, WORD *name_len, WMT_ATTR_DATATYPE *type, BYTE *value, DWORD *size)
{
    const WCHAR *attribute_name;
    unsigned int i;
    HRESULT hr;
    bool hidden;
    WORD len;

    EnterCriticalSection(&reader->cs);
    if (!reader->wg_parser)
    {
        LeaveCriticalSection(&reader->cs);
        return index < ARRAY_SIZE(file_attributes) ? NS_E_INVALID_REQUEST : ASF_E_NOTFOUND;
    }

    for (i = 0; (attribute_name = wm_reader_get_attribute_name(reader, i, &hidden)); ++i)
    {
        if (hidden && !with_hidden)
            continue;
        if (!index--)
            break;
    }
    if (!attribute_name)
    {
        LeaveCriticalSection(&reader->cs);
        return ASF_E_NOTFOUND;
    }

    len = wcslen(attribute_name) + 1;
    if (name && *name_len < len)
        hr = ASF_E_BUFFERTOOSMALL;
    else
        hr = wm_reader_get_attribute(reader, i, type, value, size);
    *name_len = len;
    if (SUCCEEDED(hr) && name)
        memcpy(name, attribute_name, len * sizeof(WCHAR));

    LeaveCriticalSection(&reader->cs);
    return hr;
}

static HRESULT WINAPI header_info_GetAttributeCount(IWMHeaderInfo3 *iface, WORD stream_number, WORD *count)
{
    struct wm_reader *reader = impl_from_IWMHeaderInfo3(iface);
    HRESULT hr = S_OK;

    TRACE("reader %p, stream_number %u, count %p.\n", reader, stream_number, count);

    if (!count)
        return E_INVALIDARG;

    EnterCriticalSection(&reader->cs);
    if (!reader->wg_parser)
        hr = NS_E_INVALID_REQUEST;
    else if (stream_number)
        hr = E_INVALIDARG;
    else
        *count = wm_reader_get_attribute_count(reader, false);
    LeaveCriticalSection(&reader->cs);
    return hr;
}

static HRESULT WINAPI header_info_GetAttributeByIndex(IWMHeaderInfo3 *iface, WORD index, WORD *stream_number,
        WCHAR *name, WORD *name_len, WMT_ATTR_DATATYPE *type, BYTE *value, WORD *size)
{
    struct wm_reader *reader = impl_from_IWMHeaderInfo3(iface);
    DWORD long_size;
    HRESULT hr;

    TRACE("reader %p, index %u, stream_number %p, name %p, name_len %p, type %p, value %p, size %p.\n",
            reader, index, stream_number, name, name_len, type, value, size);

    if (!stream_number || !name_len || !type || !size)
        return E_INVALIDARG;
    if (*stream_number)
        return E_INVALIDARG;

    long_size = *size;
    hr = wm_reader_get_attribute_by_index(reader, false, index, name, name_len, type, value, &long_size);
    *size = long_size;
    return hr;
}

static HRESULT WINAPI header_info_GetAttributeByName(IWMHeaderInfo3 *iface, WORD *stream_number,
        const WCHAR *name, WMT_ATTR_DATATYPE *type, BYTE *value, WORD *size)
{
    struct wm_reader *reader = impl_from_IWMHeaderInfo3(iface);
    const WCHAR *attribute_name;
    HRESULT hr = ASF_E_NOTFOUND;
    DWORD long_size;
    unsigned int i;
    bool hidden;

    TRACE("reader %p, stream_number %p, name %s, type %p, value %p, size %u.\n",
            reader, stream_number, debugstr_w(name), type, value, *size);

    if (!stream_number)
        return E_INVALIDARG;

    EnterCriticalSection(&reader->cs);
    if (!reader->wg_parser)
    {
        LeaveCriticalSection(&reader->cs);
        return NS_E_INVALID_REQUEST;
    }

    /* TODO: attributes of streams */
    for (i = 0; !*stream_number && (attribute_name = wm_reader_get_attribute_name(reader, i, &hidden)); ++i)
    {
        if (hidden || wcsicmp(name, attribute_name))
            continue;

        long_size = *size;
        hr = wm_reader_get_attribute(reader, i, type, value, &long_size);
        *size = long_size;
        break;
    }
    LeaveCriticalSection(&reader->cs);

    if (hr == ASF_E_NOTFOUND)
        TRACE("No attribute %s for stream %u.\n", debugstr_w(name), *stream_number);
    return hr;
}

static HRESULT WINAPI header_info_SetAttribute(IWMHeaderInfo3 *iface, WORD stream_number,
        const WCHAR *name, WMT_ATTR_DATATYPE type, const BYTE *value, WORD size)
{
    FIXME("iface %p, stream_number %u, name %s, type %#x, value %p, size %u, stub!\n",
            iface, stream_number, debugstr_w(name), type, value, size);
    return E_NOTIMPL;
}

/* TODO: read the markers and scripts of ASF files, other files have none */
static HRESULT WINAPI header_info_GetMarkerCount(IWMHeaderInfo3 *iface, WORD *count)
{
    struct wm_reader *reader = impl_from_IWMHeaderInfo3(iface);
    HRESULT hr = S_OK;

    TRACE("reader %p, count %p.\n", reader, count);

    if (!count)
        return E_INVALIDARG;

    EnterCriticalSection(&reader->cs);
    if (!reader->wg_parser)
        hr = NS_E_BUSY;
    else
        *count = 0;
    LeaveCriticalSection(&reader->cs);
    return hr;
}

static HRESULT WINAPI header_info_GetMarker(IWMHeaderInfo3 *iface,
        WORD index, WCHAR *name, WORD *len, QWORD *time)
{
    struct wm_reader *reader = impl_from_IWMHeaderInfo3(iface);

    TRACE("reader %p, index %u, name %p, len %p, time %p.\n", reader, index, name, len, time);

    return reader->wg_parser ? ASF_E_NOTFOUND : NS_E_BUSY;
}

static HRESULT WINAPI header_info_AddMarker(IWMHeaderInfo3 *iface, const WCHAR *name, QWORD time)
{
    FIXME("iface %p, name %s, time %s, stub!\n", iface, debugstr_w(name), debugstr_time(time));
    return E_NOTIMPL;
}

static HRESULT WINAPI header_info_RemoveMarker(IWMHeaderInfo3 *iface, WORD index)
{
    FIXME("iface %p, index %u, stub!\n", iface, index);
    return E_NOTIMPL;
}

static HRESULT WINAPI header_info_GetScriptCount(IWMHeaderInfo3 *iface, WORD *count)
{
    struct wm_reader *reader = impl_from_IWMHeaderInfo3(iface);
    HRESULT hr = S_OK;

    TRACE("reader %p, count %p.\n", reader, count);

    if (!count)
        return E_INVALIDARG;

    EnterCriticalSection(&reader->cs);
    if (!reader->wg_parser)
        hr = NS_E_BUSY;
    else
        *count = 0;
    LeaveCriticalSection(&reader->cs);
    return hr;
}

static HRESULT WINAPI header_info_GetScript(IWMHeaderInfo3 *iface, WORD index, WCHAR *type,
        WORD *type_len, WCHAR *command, WORD *command_len, QWORD *time)
{
    struct wm_reader *reader = impl_from_IWMHeaderInfo3(iface);

    TRACE("reader %p, index %u, type %p, type_len %p, command %p, command_len %p, time %p.\n",
            reader, index, type, type_len, command, command_len, time);

    return reader->wg_parser ? ASF_E_NOTFOUND : NS_E_BUSY;
}

static HRESULT WINAPI header_info_AddScript(IWMHeaderInfo3 *iface,
        const WCHAR *type, const WCHAR *command, QWORD time)
{
    FIXME("iface %p, type %s, command %s, time %s, stub!\n",
            iface, debugstr_w(type), debugstr_w(command), debugstr_time(time));
    return E_NOTIMPL;
}

static HRESULT WINAPI header_info_RemoveScript(IWMHeaderInfo3 *iface, WORD index)
{
    FIXME("iface %p, index %u, stub!\n", iface, index);
    return E_NOTIMPL;
}

/* TODO: read the codec list of ASF files */
static HRESULT WINAPI header_info_GetCodecInfoCount(IWMHeaderInfo3 *iface, DWORD *count)
{
    struct wm_reader *reader = impl_from_IWMHeaderInfo3(iface);
    HRESULT hr = S_OK;

    TRACE("reader %p, count %p.\n", reader, count);

    if (!count)
        return E_INVALIDARG;

    EnterCriticalSection(&reader->cs);
    if (!reader->wg_parser)
        hr = NS_E_BUSY;
    else
        *count = wg_parser_is_mp3(reader->wg_parser) ? 1 : 0;
    LeaveCriticalSection(&reader->cs);
    return hr;
}

static HRESULT WINAPI header_info_GetCodecInfo(IWMHeaderInfo3 *iface, DWORD index, WORD *name_len,
        WCHAR *name, WORD *desc_len, WCHAR *desc, WMT_CODEC_INFO_TYPE *type, WORD *size, BYTE *info)
{
    static const WCHAR mp3_name[] = L"MPEG Audio Layer-3";
    struct wm_reader *reader = impl_from_IWMHeaderInfo3(iface);
    WORD name_capacity, desc_capacity;
    WCHAR mp3_desc[24];
    HRESULT hr = S_OK;

    TRACE("reader %p, index %lu, name_len %p, name %p, desc_len %p, desc %p, type %p, size %p, info %p.\n",
            reader, index, name_len, name, desc_len, desc, type, size, info);

    if (!name_len || !desc_len || !type || !size)
        return E_INVALIDARG;

    EnterCriticalSection(&reader->cs);
    if (!reader->wg_parser)
        hr = NS_E_BUSY;
    else if (index || !wg_parser_is_mp3(reader->wg_parser))
        hr = ASF_E_NOTFOUND;
    else
        swprintf(mp3_desc, ARRAY_SIZE(mp3_desc), L"%uKbps", (unsigned int)(wg_parser_get_bitrate(reader->wg_parser) / 1000));
    LeaveCriticalSection(&reader->cs);
    if (FAILED(hr))
        return hr;

    name_capacity = *name_len;
    desc_capacity = *desc_len;
    *name_len = ARRAY_SIZE(mp3_name);
    *desc_len = wcslen(mp3_desc) + 1;
    *type = WMT_CODECINFO_AUDIO;
    *size = 0;
    if ((name && name_capacity < *name_len) || (desc && desc_capacity < *desc_len))
        return ASF_E_BUFFERTOOSMALL;
    if (name)
        memcpy(name, mp3_name, sizeof(mp3_name));
    if (desc)
        memcpy(desc, mp3_desc, *desc_len * sizeof(WCHAR));
    return S_OK;
}

static HRESULT WINAPI header_info_GetAttributeCountEx(IWMHeaderInfo3 *iface, WORD stream_number, WORD *count)
{
    struct wm_reader *reader = impl_from_IWMHeaderInfo3(iface);
    HRESULT hr = S_OK;

    TRACE("reader %p, stream_number %u, count %p.\n", reader, stream_number, count);

    if (!count)
        return E_INVALIDARG;

    EnterCriticalSection(&reader->cs);
    if (!reader->wg_parser)
        hr = NS_E_INVALID_REQUEST;
    /* 0xffff stands for the attributes of the file and of all streams */
    else if (stream_number && stream_number != 0xffff)
        hr = E_INVALIDARG;
    else
        *count = wm_reader_get_attribute_count(reader, true);
    LeaveCriticalSection(&reader->cs);
    return hr;
}

static HRESULT WINAPI header_info_GetAttributeIndices(IWMHeaderInfo3 *iface, WORD stream_number,
        const WCHAR *name, WORD *lang_index, WORD *indices, WORD *count)
{
    struct wm_reader *reader = impl_from_IWMHeaderInfo3(iface);
    const WORD capacity = count ? *count : 0;
    const WCHAR *attribute_name;
    HRESULT hr = S_OK;
    WORD i, found = 0;
    bool hidden;

    TRACE("reader %p, stream_number %u, name %s, lang_index %p, indices %p, count %p.\n",
            reader, stream_number, debugstr_w(name), lang_index, indices, count);

    if (!count)
        return E_INVALIDARG;

    EnterCriticalSection(&reader->cs);
    /* 0xffff stands for the attributes of the file and of all streams */
    if (!reader->wg_parser)
        hr = NS_E_BUSY;
    else if ((stream_number && stream_number != 0xffff) || (name && !*name) || (!name && stream_number))
        hr = E_INVALIDARG;
    else if (lang_index && *lang_index)
        hr = NS_E_INVALID_REQUEST;

    if (SUCCEEDED(hr))
    {
        for (i = 0; (attribute_name = wm_reader_get_attribute_name(reader, i, &hidden)); ++i)
        {
            if (name && wcsicmp(name, attribute_name))
                continue;
            if (indices && found < capacity)
                indices[found] = i;
            ++found;
        }
        *count = found;
        if (indices && found > capacity)
            hr = NS_E_SDK_BUFFERTOOSMALL;
    }
    LeaveCriticalSection(&reader->cs);
    return hr;
}

static HRESULT WINAPI header_info_GetAttributeByIndexEx(IWMHeaderInfo3 *iface,
        WORD stream_number, WORD index, WCHAR *name, WORD *name_len,
        WMT_ATTR_DATATYPE *type, WORD *lang_index, BYTE *value, DWORD *size)
{
    struct wm_reader *reader = impl_from_IWMHeaderInfo3(iface);
    HRESULT hr;

    TRACE("reader %p, stream_number %u, index %u, name %p, name_len %p,"
            " type %p, lang_index %p, value %p, size %p.\n",
            reader, stream_number, index, name, name_len, type, lang_index, value, size);

    if (!name_len || !type || !size)
        return E_INVALIDARG;
    if (stream_number && stream_number != 0xffff)
        return E_INVALIDARG;

    hr = wm_reader_get_attribute_by_index(reader, true, index, name, name_len, type, value, size);
    if (SUCCEEDED(hr) && lang_index)
        *lang_index = 0;
    return hr;
}

static HRESULT WINAPI header_info_ModifyAttribute(IWMHeaderInfo3 *iface, WORD stream_number,
        WORD index, WMT_ATTR_DATATYPE type, WORD lang_index, const BYTE *value, DWORD size)
{
    FIXME("iface %p, stream_number %u, index %u, type %#x, lang_index %u, value %p, size %lu, stub!\n",
            iface, stream_number, index, type, lang_index, value, size);
    return E_NOTIMPL;
}

static HRESULT WINAPI header_info_AddAttribute(IWMHeaderInfo3 *iface,
        WORD stream_number, const WCHAR *name, WORD *index,
        WMT_ATTR_DATATYPE type, WORD lang_index, const BYTE *value, DWORD size)
{
    FIXME("iface %p, stream_number %u, name %s, index %p, type %#x, lang_index %u, value %p, size %lu, stub!\n",
            iface, stream_number, debugstr_w(name), index, type, lang_index, value, size);
    return E_NOTIMPL;
}

static HRESULT WINAPI header_info_DeleteAttribute(IWMHeaderInfo3 *iface, WORD stream_number, WORD index)
{
    FIXME("iface %p, stream_number %u, index %u, stub!\n", iface, stream_number, index);
    return E_NOTIMPL;
}

static HRESULT WINAPI header_info_AddCodecInfo(IWMHeaderInfo3 *iface, const WCHAR *name,
        const WCHAR *desc, WMT_CODEC_INFO_TYPE type, WORD size, BYTE *info)
{
    FIXME("iface %p, name %s, desc %s, type %#x, size %u, info %p, stub!\n",
            info, debugstr_w(name), debugstr_w(desc), type, size, info);
    return E_NOTIMPL;
}

static const IWMHeaderInfo3Vtbl header_info_vtbl =
{
    header_info_QueryInterface,
    header_info_AddRef,
    header_info_Release,
    header_info_GetAttributeCount,
    header_info_GetAttributeByIndex,
    header_info_GetAttributeByName,
    header_info_SetAttribute,
    header_info_GetMarkerCount,
    header_info_GetMarker,
    header_info_AddMarker,
    header_info_RemoveMarker,
    header_info_GetScriptCount,
    header_info_GetScript,
    header_info_AddScript,
    header_info_RemoveScript,
    header_info_GetCodecInfoCount,
    header_info_GetCodecInfo,
    header_info_GetAttributeCountEx,
    header_info_GetAttributeIndices,
    header_info_GetAttributeByIndexEx,
    header_info_ModifyAttribute,
    header_info_AddAttribute,
    header_info_DeleteAttribute,
    header_info_AddCodecInfo,
};

static struct wm_reader *impl_from_IWMLanguageList(IWMLanguageList *iface)
{
    return CONTAINING_RECORD(iface, struct wm_reader, IWMLanguageList_iface);
}

static HRESULT WINAPI language_list_QueryInterface(IWMLanguageList *iface, REFIID iid, void **out)
{
    struct wm_reader *reader = impl_from_IWMLanguageList(iface);
    return IUnknown_QueryInterface(reader->outer, iid, out);
}

static ULONG WINAPI language_list_AddRef(IWMLanguageList *iface)
{
    struct wm_reader *reader = impl_from_IWMLanguageList(iface);
    return IUnknown_AddRef(reader->outer);
}

static ULONG WINAPI language_list_Release(IWMLanguageList *iface)
{
    struct wm_reader *reader = impl_from_IWMLanguageList(iface);
    return IUnknown_Release(reader->outer);
}

/* TODO: the language list of ASF files, native reports this for files without one */
static const WCHAR default_language[] = L"en-us";

static HRESULT WINAPI language_list_GetLanguageCount(IWMLanguageList *iface, WORD *count)
{
    TRACE("iface %p, count %p.\n", iface, count);

    if (!count)
        return E_INVALIDARG;
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI language_list_GetLanguageDetails(IWMLanguageList *iface,
        WORD index, WCHAR *lang, WORD *len)
{
    WORD capacity;

    TRACE("iface %p, index %u, lang %p, len %p.\n", iface, index, lang, len);

    if (index || !len)
        return E_INVALIDARG;

    capacity = *len;
    *len = ARRAY_SIZE(default_language);
    if (!lang)
        return S_OK;
    if (capacity < ARRAY_SIZE(default_language))
        return NS_E_SDK_BUFFERTOOSMALL;
    memcpy(lang, default_language, sizeof(default_language));
    return S_OK;
}

static HRESULT WINAPI language_list_AddLanguageByRFC1766String(IWMLanguageList *iface,
        const WCHAR *lang, WORD *index)
{
    FIXME("iface %p, lang %s, index %p, stub!\n", iface, debugstr_w(lang), index);
    return E_NOTIMPL;
}

static const IWMLanguageListVtbl language_list_vtbl =
{
    language_list_QueryInterface,
    language_list_AddRef,
    language_list_Release,
    language_list_GetLanguageCount,
    language_list_GetLanguageDetails,
    language_list_AddLanguageByRFC1766String,
};

static struct wm_reader *impl_from_IWMPacketSize2(IWMPacketSize2 *iface)
{
    return CONTAINING_RECORD(iface, struct wm_reader, IWMPacketSize2_iface);
}

static HRESULT WINAPI packet_size_QueryInterface(IWMPacketSize2 *iface, REFIID iid, void **out)
{
    struct wm_reader *reader = impl_from_IWMPacketSize2(iface);
    return IUnknown_QueryInterface(reader->outer, iid, out);
}

static ULONG WINAPI packet_size_AddRef(IWMPacketSize2 *iface)
{
    struct wm_reader *reader = impl_from_IWMPacketSize2(iface);
    return IUnknown_AddRef(reader->outer);
}

static ULONG WINAPI packet_size_Release(IWMPacketSize2 *iface)
{
    struct wm_reader *reader = impl_from_IWMPacketSize2(iface);
    return IUnknown_Release(reader->outer);
}

static HRESULT WINAPI packet_size_GetMaxPacketSize(IWMPacketSize2 *iface, DWORD *size)
{
    FIXME("iface %p, size %p, stub!\n", iface, size);
    return E_NOTIMPL;
}

static HRESULT WINAPI packet_size_SetMaxPacketSize(IWMPacketSize2 *iface, DWORD size)
{
    FIXME("iface %p, size %lu, stub!\n", iface, size);
    return E_NOTIMPL;
}

static HRESULT WINAPI packet_size_GetMinPacketSize(IWMPacketSize2 *iface, DWORD *size)
{
    FIXME("iface %p, size %p, stub!\n", iface, size);
    return E_NOTIMPL;
}

static HRESULT WINAPI packet_size_SetMinPacketSize(IWMPacketSize2 *iface, DWORD size)
{
    FIXME("iface %p, size %lu, stub!\n", iface, size);
    return E_NOTIMPL;
}

static const IWMPacketSize2Vtbl packet_size_vtbl =
{
    packet_size_QueryInterface,
    packet_size_AddRef,
    packet_size_Release,
    packet_size_GetMaxPacketSize,
    packet_size_SetMaxPacketSize,
    packet_size_GetMinPacketSize,
    packet_size_SetMinPacketSize,
};

static struct wm_reader *impl_from_IWMReaderPlaylistBurn(IWMReaderPlaylistBurn *iface)
{
    return CONTAINING_RECORD(iface, struct wm_reader, IWMReaderPlaylistBurn_iface);
}

static HRESULT WINAPI playlist_QueryInterface(IWMReaderPlaylistBurn *iface, REFIID iid, void **out)
{
    struct wm_reader *reader = impl_from_IWMReaderPlaylistBurn(iface);
    return IUnknown_QueryInterface(reader->outer, iid, out);
}

static ULONG WINAPI playlist_AddRef(IWMReaderPlaylistBurn *iface)
{
    struct wm_reader *reader = impl_from_IWMReaderPlaylistBurn(iface);
    return IUnknown_AddRef(reader->outer);
}

static ULONG WINAPI playlist_Release(IWMReaderPlaylistBurn *iface)
{
    struct wm_reader *reader = impl_from_IWMReaderPlaylistBurn(iface);
    return IUnknown_Release(reader->outer);
}

static HRESULT WINAPI playlist_InitPlaylistBurn(IWMReaderPlaylistBurn *iface, DWORD count,
        const WCHAR **filenames, IWMStatusCallback *callback, void *context)
{
    FIXME("iface %p, count %lu, filenames %p, callback %p, context %p, stub!\n",
            iface, count, filenames, callback, context);
    return E_NOTIMPL;
}

static HRESULT WINAPI playlist_GetInitResults(IWMReaderPlaylistBurn *iface, DWORD count, HRESULT *hrs)
{
    FIXME("iface %p, count %lu, hrs %p, stub!\n", iface, count, hrs);
    return E_NOTIMPL;
}

static HRESULT WINAPI playlist_Cancel(IWMReaderPlaylistBurn *iface)
{
    FIXME("iface %p, stub!\n", iface);
    return E_NOTIMPL;
}

static HRESULT WINAPI playlist_EndPlaylistBurn(IWMReaderPlaylistBurn *iface, HRESULT hr)
{
    FIXME("iface %p, hr %#lx, stub!\n", iface, hr);
    return E_NOTIMPL;
}

static const IWMReaderPlaylistBurnVtbl playlist_vtbl =
{
    playlist_QueryInterface,
    playlist_AddRef,
    playlist_Release,
    playlist_InitPlaylistBurn,
    playlist_GetInitResults,
    playlist_Cancel,
    playlist_EndPlaylistBurn,
};

static struct wm_reader *impl_from_IWMReaderTimecode(IWMReaderTimecode *iface)
{
    return CONTAINING_RECORD(iface, struct wm_reader, IWMReaderTimecode_iface);
}

static HRESULT WINAPI timecode_QueryInterface(IWMReaderTimecode *iface, REFIID iid, void **out)
{
    struct wm_reader *reader = impl_from_IWMReaderTimecode(iface);
    return IUnknown_QueryInterface(reader->outer, iid, out);
}

static ULONG WINAPI timecode_AddRef(IWMReaderTimecode *iface)
{
    struct wm_reader *reader = impl_from_IWMReaderTimecode(iface);
    return IUnknown_AddRef(reader->outer);
}

static ULONG WINAPI timecode_Release(IWMReaderTimecode *iface)
{
    struct wm_reader *reader = impl_from_IWMReaderTimecode(iface);
    return IUnknown_Release(reader->outer);
}

static HRESULT WINAPI timecode_GetTimecodeRangeCount(IWMReaderTimecode *iface,
        WORD stream_number, WORD *count)
{
    FIXME("iface %p, stream_number %u, count %p, stub!\n", iface, stream_number, count);
    return E_NOTIMPL;
}

static HRESULT WINAPI timecode_GetTimecodeRangeBounds(IWMReaderTimecode *iface,
        WORD stream_number, WORD index, DWORD *start, DWORD *end)
{
    FIXME("iface %p, stream_number %u, index %u, start %p, end %p, stub!\n",
            iface, stream_number, index, start, end);
    return E_NOTIMPL;
}

static const IWMReaderTimecodeVtbl timecode_vtbl =
{
    timecode_QueryInterface,
    timecode_AddRef,
    timecode_Release,
    timecode_GetTimecodeRangeCount,
    timecode_GetTimecodeRangeBounds,
};

static void free_stream_buffers(struct wm_reader *reader)
{
    unsigned int i;

    for (i = 0; i < reader->stream_count; ++i)
    {
        struct wm_stream *stream = &reader->streams[i];

        if (stream->current_buffer.size)
        {
            wg_parser_stream_release_buffer(stream->wg_stream);
            stream->current_buffer.size = 0;
            stream->current_buffer_offset = 0;
        }
    }
}

static void release_stream_allocators(struct wm_reader *reader)
{
    unsigned int i;

    for (i = 0; i < reader->stream_count; ++i)
    {
        struct wm_stream *stream = &reader->streams[i];

        if (stream->output_allocator)
            IWMReaderAllocatorEx_Release(stream->output_allocator);
        stream->output_allocator = NULL;
        if (stream->stream_allocator)
            IWMReaderAllocatorEx_Release(stream->stream_allocator);
        stream->stream_allocator = NULL;
    }
}

static DWORD wm_stream_get_output_order_key(struct wm_stream *stream)
{
    struct wg_format codec_format;

    if (stream->format.major_type != WG_MAJOR_TYPE_AUDIO)
        return 0;

    wg_parser_stream_get_codec_format(stream->wg_stream, &codec_format);
    if (codec_format.major_type == WG_MAJOR_TYPE_AUDIO_WMA)
        return codec_format.u.audio.bitrate;
    return 0;
}

static void wm_reader_assign_outputs(struct wm_reader *reader)
{
    DWORD output = 0;
    unsigned int pass;
    WORD i;

    for (i = 0; i < reader->stream_count; ++i)
        reader->streams[i].output = ~0u;

    /* TODO: streams listed in the stream prioritization object take the first outputs, in its order. */
    /* TODO: streams of one mutual exclusion take a single output. */
    /* FIXME: non-audio streams keep stream number order; their bitrate key is not read from the header. */
    for (pass = 0; pass < 2; ++pass)
    {
        for (;;)
        {
            struct wm_stream *best = NULL;
            DWORD best_key = 0;

            for (i = 0; i < reader->stream_count; ++i)
            {
                struct wm_stream *stream = &reader->streams[i];
                bool audio = stream->format.major_type == WG_MAJOR_TYPE_AUDIO;
                DWORD key;

                if (stream->output != ~0u || audio != !pass)
                    continue;
                key = wm_stream_get_output_order_key(stream);
                if (!best || key < best_key)
                {
                    best = stream;
                    best_key = key;
                }
            }

            if (!best)
                break;
            best->output = output++;
        }
    }

    assert(output == reader->stream_count);
}

static HRESULT init_stream(struct wm_reader *reader)
{
    wg_parser_t wg_parser;
    unsigned int j;
    HRESULT hr;
    WORD i;

    if (!(wg_parser = wg_parser_create(FALSE)))
        return E_OUTOFMEMORY;
    wg_parser_set_read_callback(wg_parser, wm_reader_read_data, reader);

    reader->wg_parser = wg_parser;
    reader->read_thread_shutdown = false;

    if (!(reader->read_sem = CreateSemaphoreA(NULL, 1, LONG_MAX, NULL)))
    {
        hr = E_OUTOFMEMORY;
        goto out_destroy_parser;
    }

    if (!(reader->read_thread = CreateThread(NULL, 0, read_thread, reader, 0, NULL)))
    {
        hr = E_OUTOFMEMORY;
        goto out_destroy_parser;
    }

    if (FAILED(hr = wg_parser_connect(reader->wg_parser, reader->file_size, reader->filename)))
    {
        ERR("Failed to connect parser, hr %#lx.\n", hr);
        goto out_shutdown_thread;
    }

    reader->stream_count = wg_parser_get_stream_count(reader->wg_parser);

    if (!(reader->streams = calloc(reader->stream_count, sizeof(*reader->streams))))
    {
        hr = E_OUTOFMEMORY;
        goto out_disconnect_parser;
    }

    for (i = 0; i < reader->stream_count; ++i)
    {
        struct wm_stream *stream = &reader->streams[i];

        stream->wg_stream = wg_parser_get_stream(reader->wg_parser, i);
        stream->reader = reader;
        stream->index = i;
        stream->selection = WMT_ON;
        for (j = 0; j < ARRAY_SIZE(output_settings); ++j)
            stream->settings[j] = output_settings[j].default_value;
        wg_parser_stream_get_current_format(stream->wg_stream, &stream->format);
        if (stream->format.major_type == WG_MAJOR_TYPE_AUDIO)
        {
            /* R.U.S.E enumerates available audio types, picks the first one it
             * likes, and then sets the wrong stream to that type. libav might
             * give us WG_AUDIO_FORMAT_F32LE by default, which will result in
             * the game incorrectly interpreting float data as integer.
             * Therefore just match native and always set our default format to
             * S16LE. */
            stream->format.u.audio.format = WG_AUDIO_FORMAT_S16LE;
        }
        else if (stream->format.major_type == WG_MAJOR_TYPE_VIDEO)
        {
            /* Call of Juarez: Bound in Blood breaks if I420 is enumerated.
             * Some native decoders output I420, but the msmpeg4v3 decoder
             * never does.
             *
             * Shadowgrounds provides wmv3 video and assumes that the initial
             * video type will be BGR. */
            stream->format.u.video.format = WG_VIDEO_FORMAT_BGR;

            /* API consumers expect RGB video to be bottom-up. */
            if (stream->format.u.video.height > 0)
                stream->format.u.video.height = -stream->format.u.video.height;
        }
        wg_parser_stream_enable(stream->wg_stream, &stream->format);
    }

    wm_reader_assign_outputs(reader);

    /* We probably discarded events because streams weren't enabled yet.
     * Now that they're all enabled seek back to the start again. */
    wg_parser_stream_seek(reader->streams[0].wg_stream, 1.0, 0, 0,
            AM_SEEKING_AbsolutePositioning, AM_SEEKING_NoPositioning);
    /* Pause the read thread */
    if (WaitForSingleObject(reader->read_sem, INFINITE) != WAIT_OBJECT_0)
    {
        ERR("Failed to wait for read semaphore.\n");
        goto out_disconnect_parser;
    }
    return S_OK;

out_disconnect_parser:
    wg_parser_disconnect(reader->wg_parser);

out_shutdown_thread:
    EnterCriticalSection(&reader->shutdown_cs);
    reader->read_thread_shutdown = true;
    LeaveCriticalSection(&reader->shutdown_cs);
    WaitForSingleObject(reader->read_thread, INFINITE);
    CloseHandle(reader->read_thread);
    reader->read_thread = NULL;

out_destroy_parser:
    if (reader->read_sem)
    {
        CloseHandle(reader->read_sem);
        reader->read_sem = NULL;
    }
    wg_parser_destroy(reader->wg_parser);
    reader->wg_parser = 0;

    return hr;
}

static HRESULT reinit_stream(struct wm_reader *reader, bool read_compressed)
{
    wg_parser_t wg_parser;
    HRESULT hr;
    WORD i;

    ReleaseSemaphore(reader->read_sem, 1, NULL);

    free_stream_buffers(reader);

    wg_parser_disconnect(reader->wg_parser);

    EnterCriticalSection(&reader->shutdown_cs);
    reader->read_thread_shutdown = true;
    LeaveCriticalSection(&reader->shutdown_cs);
    WaitForSingleObject(reader->read_thread, INFINITE);
    CloseHandle(reader->read_thread);
    CloseHandle(reader->read_sem);
    reader->read_thread = NULL;
    reader->read_sem = NULL;

    wg_parser_destroy(reader->wg_parser);
    reader->wg_parser = 0;

    if (!(wg_parser = wg_parser_create(read_compressed)))
        return E_OUTOFMEMORY;
    wg_parser_set_read_callback(wg_parser, wm_reader_read_data, reader);

    reader->wg_parser = wg_parser;
    reader->read_thread_shutdown = false;
    if (!(reader->read_sem = CreateSemaphoreA(NULL, 1, LONG_MAX, NULL)))
    {
        hr = E_OUTOFMEMORY;
        goto out_destroy_parser;
    }

    if (!(reader->read_thread = CreateThread(NULL, 0, read_thread, reader, 0, NULL)))
    {
        hr = E_OUTOFMEMORY;
        goto out_destroy_parser;
    }

    if (FAILED(hr = wg_parser_connect(reader->wg_parser, reader->file_size, reader->filename)))
    {
        ERR("Failed to connect parser, hr %#lx.\n", hr);
        goto out_shutdown_thread;
    }

    assert(reader->stream_count == wg_parser_get_stream_count(reader->wg_parser));

    for (i = 0; i < reader->stream_count; ++i)
    {
        struct wm_stream *stream = &reader->streams[i];
        struct wg_format format;

        stream->wg_stream = wg_parser_get_stream(reader->wg_parser, i);
        stream->reader = reader;
        wg_parser_stream_get_current_format(stream->wg_stream, &format);
        if (stream->selection == WMT_ON)
            wg_parser_stream_enable(stream->wg_stream, read_compressed ? &format : &stream->format);
    }

    /* We probably discarded events because streams weren't enabled yet.
     * Now that they're all enabled seek back to the start again. */
    wg_parser_stream_seek(reader->streams[0].wg_stream, 1.0, 0, 0,
            AM_SEEKING_AbsolutePositioning, AM_SEEKING_NoPositioning);
    if (WaitForSingleObject(reader->read_sem, INFINITE) != WAIT_OBJECT_0)
    {
        ERR("Failed to wait for read semaphore.\n");
        goto out_shutdown_thread;
    }

    return S_OK;

out_shutdown_thread:
    EnterCriticalSection(&reader->shutdown_cs);
    reader->read_thread_shutdown = true;
    LeaveCriticalSection(&reader->shutdown_cs);
    WaitForSingleObject(reader->read_thread, INFINITE);
    CloseHandle(reader->read_thread);
    reader->read_thread = NULL;

out_destroy_parser:
    if (reader->read_sem)
    {
        CloseHandle(reader->read_sem);
        reader->read_sem = NULL;
    }
    free_stream_buffers(reader);
    release_stream_allocators(reader);
    wg_parser_destroy(reader->wg_parser);
    reader->wg_parser = 0;

    return hr;
}

static struct wm_stream *wm_reader_get_stream_by_stream_number(struct wm_reader *reader, WORD stream_number)
{
    if (stream_number && stream_number <= reader->stream_count)
        return &reader->streams[stream_number - 1];
    WARN("Invalid stream number %u.\n", stream_number);
    return NULL;
}

static const enum wg_video_format video_formats[] =
{
    /* Try to prefer YUV formats over RGB ones. Most decoders output in the
     * YUV color space, and it's generally much less expensive for
     * videoconvert to do YUV -> YUV transformations. */
    WG_VIDEO_FORMAT_NV12,
    WG_VIDEO_FORMAT_YV12,
    WG_VIDEO_FORMAT_YUY2,
    WG_VIDEO_FORMAT_UYVY,
    WG_VIDEO_FORMAT_YVYU,
    WG_VIDEO_FORMAT_BGRx,
    WG_VIDEO_FORMAT_BGR,
    WG_VIDEO_FORMAT_RGB16,
    WG_VIDEO_FORMAT_RGB15,
};

static const char *get_major_type_string(enum wg_major_type type)
{
    switch (type)
    {
        case WG_MAJOR_TYPE_AUDIO:
            return "audio";
        case WG_MAJOR_TYPE_AUDIO_MPEG1:
            return "mpeg1-audio";
        case WG_MAJOR_TYPE_AUDIO_MPEG4:
            return "mpeg4-audio";
        case WG_MAJOR_TYPE_AUDIO_WMA:
            return "wma";
        case WG_MAJOR_TYPE_VIDEO:
            return "video";
        case WG_MAJOR_TYPE_VIDEO_CINEPAK:
            return "cinepak";
        case WG_MAJOR_TYPE_VIDEO_H264:
            return "h264";
        case WG_MAJOR_TYPE_VIDEO_WMV:
            return "wmv";
        case WG_MAJOR_TYPE_VIDEO_INDEO:
            return "indeo";
        case WG_MAJOR_TYPE_VIDEO_MPEG1:
            return "mpeg1-video";
        case WG_MAJOR_TYPE_UNKNOWN:
            return "unknown";
    }
    assert(0);
    return NULL;
}

static HRESULT wm_stream_allocate_sample(struct wm_stream *stream, DWORD size, INSSBuffer **sample)
{
    struct buffer *buffer;

    if (!stream->read_compressed && stream->output_allocator)
        return IWMReaderAllocatorEx_AllocateForOutputEx(stream->output_allocator, stream->output,
                size, sample, 0, 0, 0, NULL);

    if (stream->read_compressed && stream->stream_allocator)
        return IWMReaderAllocatorEx_AllocateForStreamEx(stream->stream_allocator, stream->index + 1,
                size, sample, 0, 0, 0, NULL);

    /* FIXME: Should these be pooled? */
    if (!(buffer = calloc(1, offsetof(struct buffer, data[size]))))
        return E_OUTOFMEMORY;
    buffer->INSSBuffer_iface.lpVtbl = &buffer_vtbl;
    buffer->refcount = 1;
    buffer->capacity = size;

    TRACE("Created buffer %p.\n", buffer);
    *sample = &buffer->INSSBuffer_iface;
    return S_OK;
}

/* The caller holds both locks. */
static HRESULT wm_reader_read_stream_sample(struct wm_reader *reader, struct wg_parser_buffer *buffer,
        INSSBuffer **sample, QWORD *pts, QWORD *duration, DWORD *flags)
{
    struct wm_stream *stream;
    DWORD size, capacity;
    HRESULT hr;
    BYTE *data;

    if (!(stream = wm_reader_get_stream_by_stream_number(reader, buffer->stream + 1)))
        return E_INVALIDARG;

    TRACE("Got buffer for '%s' stream %p.\n", get_major_type_string(stream->format.major_type), stream);

    capacity = buffer->size - stream->current_buffer_offset;
    if (stream->format.major_type == WG_MAJOR_TYPE_AUDIO)
        capacity = min(capacity, 16384);

    LeaveCriticalSection(&reader->cs);
    hr = wm_stream_allocate_sample(stream, capacity, sample);
    EnterCriticalSection(&reader->cs);
    if (FAILED(hr))
    {
        ERR("Failed to allocate sample of %lu bytes, hr %#lx.\n", capacity, hr);
        wg_parser_stream_release_buffer(stream->wg_stream);
        return NS_E_NO_MORE_SAMPLES;
    }

    if (FAILED(hr = INSSBuffer_GetBufferAndLength(*sample, &data, &size)))
        ERR("Failed to get data pointer, hr %#lx.\n", hr);

    size = min(buffer->size - stream->current_buffer_offset, capacity);
    if (!wg_parser_stream_copy_buffer(stream->wg_stream, data, stream->current_buffer_offset, size))
    {
        /* The GStreamer pin has been flushed. */
        INSSBuffer_Release(*sample);
        *sample = NULL;
        return S_FALSE;
    }

    if (FAILED(hr = INSSBuffer_SetLength(*sample, size)))
        ERR("Failed to set size %lu, hr %#lx.\n", size, hr);

    *pts = buffer->pts + buffer->duration * (uint64_t)stream->current_buffer_offset / buffer->size;
    *duration = buffer->duration * (uint64_t)size / buffer->size;

    if (!buffer->has_pts)
    {
        FIXME("Missing PTS.\n");
        *pts = 0;
    }
    if (!buffer->has_duration)
    {
        FIXME("Missing duration.\n");
        *duration = 0;
    }

    *flags = 0;
    if (buffer->discontinuity)
        *flags |= WM_SF_DISCONTINUITY;
    if (!buffer->delta)
        *flags |= WM_SF_CLEANPOINT;

    stream->current_buffer_offset += size;
    if (stream->current_buffer_offset == buffer->size)
    {
        TRACE("Current buffer exhausted, releasing.\n");
        stream->current_buffer.size = 0;
        stream->current_buffer_offset = 0;
        wg_parser_stream_release_buffer(stream->wg_stream);
    }
    else
    {
        TRACE("Keeping buffer around, %lu bytes still available.\n", buffer->size - stream->current_buffer_offset);
        stream->current_buffer = *buffer;
    }

    return S_OK;
}

static struct wm_reader *impl_from_IUnknown(IUnknown *iface)
{
    return CONTAINING_RECORD(iface, struct wm_reader, IUnknown_inner);
}

static HRESULT WINAPI unknown_inner_QueryInterface(IUnknown *iface, REFIID iid, void **out)
{
    struct wm_reader *reader = impl_from_IUnknown(iface);

    TRACE("reader %p, iid %s, out %p.\n", reader, debugstr_guid(iid), out);

    if (IsEqualIID(iid, &IID_IUnknown)
            || IsEqualIID(iid, &IID_IWMSyncReader)
            || IsEqualIID(iid, &IID_IWMSyncReader2))
        *out = &reader->IWMSyncReader2_iface;
    else if (IsEqualIID(iid, &IID_IWMHeaderInfo)
            || IsEqualIID(iid, &IID_IWMHeaderInfo2)
            || IsEqualIID(iid, &IID_IWMHeaderInfo3))
        *out = &reader->IWMHeaderInfo3_iface;
    else if (IsEqualIID(iid, &IID_IWMLanguageList))
        *out = &reader->IWMLanguageList_iface;
    else if (IsEqualIID(iid, &IID_IWMPacketSize)
            || IsEqualIID(iid, &IID_IWMPacketSize2))
        *out = &reader->IWMPacketSize2_iface;
    else if (IsEqualIID(iid, &IID_IWMProfile)
            || IsEqualIID(iid, &IID_IWMProfile2)
            || IsEqualIID(iid, &IID_IWMProfile3))
        *out = &reader->IWMProfile3_iface;
    else if (IsEqualIID(iid, &IID_IWMReaderPlaylistBurn))
        *out = &reader->IWMReaderPlaylistBurn_iface;
    else if (IsEqualIID(iid, &IID_IWMReaderTimecode))
        *out = &reader->IWMReaderTimecode_iface;
    else
    {
        FIXME("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
        *out = NULL;
        return E_NOINTERFACE;
    }

    IUnknown_AddRef((IUnknown *)*out);
    return S_OK;
}

static ULONG WINAPI unknown_inner_AddRef(IUnknown *iface)
{
    struct wm_reader *reader = impl_from_IUnknown(iface);
    ULONG refcount = InterlockedIncrement(&reader->refcount);
    TRACE("%p increasing refcount to %lu.\n", reader, refcount);
    return refcount;
}

static ULONG WINAPI unknown_inner_Release(IUnknown *iface)
{
    struct wm_reader *reader = impl_from_IUnknown(iface);
    ULONG refcount = InterlockedDecrement(&reader->refcount);

    TRACE("%p decreasing refcount to %lu.\n", reader, refcount);

    if (!refcount)
    {
        IWMSyncReader2_Close(&reader->IWMSyncReader2_iface);

        reader->stream_cs.DebugInfo->Spare[0] = 0;
        DeleteCriticalSection(&reader->stream_cs);
        reader->cs.DebugInfo->Spare[0] = 0;
        DeleteCriticalSection(&reader->cs);
        reader->shutdown_cs.DebugInfo->Spare[0] = 0;
        DeleteCriticalSection(&reader->shutdown_cs);

        free(reader->streams);
        free(reader);
    }

    return refcount;
}

static const IUnknownVtbl unknown_inner_vtbl =
{
    unknown_inner_QueryInterface,
    unknown_inner_AddRef,
    unknown_inner_Release,
};

static struct wm_reader *impl_from_IWMSyncReader2(IWMSyncReader2 *iface)
{
    return CONTAINING_RECORD(iface, struct wm_reader, IWMSyncReader2_iface);
}

static HRESULT WINAPI reader_QueryInterface(IWMSyncReader2 *iface, REFIID iid, void **out)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    return IUnknown_QueryInterface(reader->outer, iid, out);
}

static ULONG WINAPI reader_AddRef(IWMSyncReader2 *iface)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    return IUnknown_AddRef(reader->outer);
}

static ULONG WINAPI reader_Release(IWMSyncReader2 *iface)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    return IUnknown_Release(reader->outer);
}

static HRESULT WINAPI reader_Close(IWMSyncReader2 *iface)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);

    TRACE("reader %p.\n", reader);

    wm_reader_lock_stream(reader);

    if (!reader->wg_parser)
    {
        wm_reader_unlock_stream(reader);
        return NS_E_INVALID_REQUEST;
    }

    ReleaseSemaphore(reader->read_sem, 1, NULL);

    free_stream_buffers(reader);
    release_stream_allocators(reader);

    wg_parser_disconnect(reader->wg_parser);

    EnterCriticalSection(&reader->shutdown_cs);
    reader->read_thread_shutdown = true;
    LeaveCriticalSection(&reader->shutdown_cs);
    WaitForSingleObject(reader->read_thread, INFINITE);
    CloseHandle(reader->read_thread);
    CloseHandle(reader->read_sem);
    reader->read_thread = NULL;
    reader->read_sem = NULL;

    wg_parser_destroy(reader->wg_parser);
    reader->wg_parser = 0;

    if (reader->source_stream)
        IStream_Release(reader->source_stream);
    reader->source_stream = NULL;
    if (reader->file)
        CloseHandle(reader->file);
    reader->file = NULL;
    free(reader->filename);
    reader->filename = NULL;

    wm_reader_unlock_stream(reader);
    return S_OK;
}

static HRESULT WINAPI reader_GetMaxOutputSampleSize(IWMSyncReader2 *iface, DWORD output_number, DWORD *size)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct wm_stream *stream;

    TRACE("reader %p, output_number %lu, size %p.\n", reader, output_number, size);

    EnterCriticalSection(&reader->cs);

    if (!(stream = get_stream_by_output_number(reader, output_number)))
    {
        LeaveCriticalSection(&reader->cs);
        return E_INVALIDARG;
    }

    *size = wg_format_get_max_size(&stream->format);

    LeaveCriticalSection(&reader->cs);
    return S_OK;
}

static HRESULT WINAPI reader_GetMaxStreamSampleSize(IWMSyncReader2 *iface, WORD stream_number, DWORD *size)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct wm_stream *stream;

    TRACE("reader %p, stream_number %u, size %p.\n", reader, stream_number, size);

    EnterCriticalSection(&reader->cs);

    if (!(stream = wm_reader_get_stream_by_stream_number(reader, stream_number)))
    {
        LeaveCriticalSection(&reader->cs);
        return E_INVALIDARG;
    }

    *size = wg_format_get_max_size(&stream->format);

    LeaveCriticalSection(&reader->cs);
    return S_OK;
}

static HRESULT WINAPI reader_GetNextSample(IWMSyncReader2 *iface,
        WORD stream_number, INSSBuffer **sample, QWORD *pts, QWORD *duration,
        DWORD *flags, DWORD *output_number, WORD *ret_stream_number)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct wm_stream *stream;
    HRESULT hr = S_FALSE;

    TRACE("reader %p, stream_number %u, sample %p, pts %p, duration %p,"
            " flags %p, output_number %p, ret_stream_number %p.\n",
            reader, stream_number, sample, pts, duration, flags, output_number, ret_stream_number);

    if (!stream_number && !output_number && !ret_stream_number)
        return E_INVALIDARG;

    ReleaseSemaphore(reader->read_sem, 1, NULL);
    wm_reader_lock_stream(reader);

    if (!stream_number)
        stream = NULL;
    else if (!(stream = wm_reader_get_stream_by_stream_number(reader, stream_number)))
        hr = E_INVALIDARG;
    else if (stream->selection == WMT_OFF)
        hr = NS_E_INVALID_REQUEST;
    else if (stream->eos)
        hr = NS_E_NO_MORE_SAMPLES;

    while (hr == S_FALSE)
    {
        struct wg_parser_buffer wg_buffer;

        if (stream && stream->current_buffer.size)
        {
            TRACE("Reusing buffer for stream %p.\n", stream);
            wg_buffer = stream->current_buffer;
            hr = S_OK;
        }
        else
        {
            bool ret;

            LeaveCriticalSection(&reader->cs);
            ret = wg_parser_stream_get_buffer(reader->wg_parser, stream ? stream->wg_stream : 0, &wg_buffer);
            EnterCriticalSection(&reader->cs);
            if (!ret)
                hr = NS_E_NO_MORE_SAMPLES;
        }

        if (SUCCEEDED(hr) && SUCCEEDED(hr = wm_reader_read_stream_sample(reader, &wg_buffer, sample, pts, duration, flags)))
            stream_number = wg_buffer.stream + 1;
    }

    if (stream && hr == NS_E_NO_MORE_SAMPLES)
        stream->eos = true;

    if (output_number && hr == S_OK)
    {
        struct wm_stream *sample_stream = wm_reader_get_stream_by_stream_number(reader, stream_number);

        assert(sample_stream);
        *output_number = sample_stream->output;
    }
    if (ret_stream_number && (hr == S_OK || stream_number))
        *ret_stream_number = stream_number;

    wm_reader_unlock_stream(reader);
    if (WaitForSingleObject(reader->read_sem, INFINITE) != WAIT_OBJECT_0)
        ERR("Failed to wait for read thread to pause.\n");
    return hr;
}

static HRESULT WINAPI reader_GetOutputCount(IWMSyncReader2 *iface, DWORD *count)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);

    TRACE("reader %p, count %p.\n", reader, count);

    EnterCriticalSection(&reader->cs);
    *count = reader->stream_count;
    LeaveCriticalSection(&reader->cs);
    return S_OK;
}

static HRESULT WINAPI reader_GetOutputFormat(IWMSyncReader2 *iface,
        DWORD output, DWORD index, IWMOutputMediaProps **props)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct wm_stream *stream;
    struct wg_format format;
    WORD stream_number;

    TRACE("reader %p, output %lu, index %lu, props %p.\n", reader, output, index, props);

    EnterCriticalSection(&reader->cs);

    if (!(stream = get_stream_by_output_number(reader, output)))
    {
        LeaveCriticalSection(&reader->cs);
        return E_INVALIDARG;
    }

    wg_parser_stream_get_current_format(stream->wg_stream, &format);

    switch (format.major_type)
    {
        case WG_MAJOR_TYPE_VIDEO:
            if (index >= ARRAY_SIZE(video_formats))
            {
                LeaveCriticalSection(&reader->cs);
                return NS_E_INVALID_OUTPUT_FORMAT;
            }
            format.u.video.format = video_formats[index];
            /* API consumers expect RGB video to be bottom-up. */
            if (format.u.video.height > 0 && wg_video_format_is_rgb(format.u.video.format))
                format.u.video.height = -format.u.video.height;
            break;

        case WG_MAJOR_TYPE_AUDIO:
            if (index)
            {
                LeaveCriticalSection(&reader->cs);
                return NS_E_INVALID_OUTPUT_FORMAT;
            }
            format.u.audio.format = WG_AUDIO_FORMAT_S16LE;
            break;

        case WG_MAJOR_TYPE_AUDIO_MPEG1:
        case WG_MAJOR_TYPE_AUDIO_MPEG4:
        case WG_MAJOR_TYPE_AUDIO_WMA:
        case WG_MAJOR_TYPE_VIDEO_CINEPAK:
        case WG_MAJOR_TYPE_VIDEO_H264:
        case WG_MAJOR_TYPE_VIDEO_WMV:
        case WG_MAJOR_TYPE_VIDEO_INDEO:
        case WG_MAJOR_TYPE_VIDEO_MPEG1:
            FIXME("Format %u not implemented!\n", format.major_type);
            break;
        case WG_MAJOR_TYPE_UNKNOWN:
            break;
    }

    stream_number = stream->index + 1;

    LeaveCriticalSection(&reader->cs);

    *props = output_props_create(&format, stream_number);
    return *props ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI reader_GetOutputFormatCount(IWMSyncReader2 *iface, DWORD output, DWORD *count)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct wm_stream *stream;
    struct wg_format format;

    TRACE("reader %p, output %lu, count %p.\n", reader, output, count);

    EnterCriticalSection(&reader->cs);

    if (!(stream = get_stream_by_output_number(reader, output)))
    {
        LeaveCriticalSection(&reader->cs);
        return E_INVALIDARG;
    }

    wg_parser_stream_get_current_format(stream->wg_stream, &format);
    switch (format.major_type)
    {
        case WG_MAJOR_TYPE_VIDEO:
            *count = ARRAY_SIZE(video_formats);
            break;

        case WG_MAJOR_TYPE_AUDIO_MPEG1:
        case WG_MAJOR_TYPE_AUDIO_MPEG4:
        case WG_MAJOR_TYPE_AUDIO_WMA:
        case WG_MAJOR_TYPE_VIDEO_CINEPAK:
        case WG_MAJOR_TYPE_VIDEO_H264:
        case WG_MAJOR_TYPE_VIDEO_WMV:
        case WG_MAJOR_TYPE_VIDEO_INDEO:
        case WG_MAJOR_TYPE_VIDEO_MPEG1:
            FIXME("Format %u not implemented!\n", format.major_type);
            /* fallthrough */
        case WG_MAJOR_TYPE_AUDIO:
        case WG_MAJOR_TYPE_UNKNOWN:
            *count = 1;
            break;
    }

    LeaveCriticalSection(&reader->cs);
    return S_OK;
}

static HRESULT WINAPI reader_GetOutputNumberForStream(IWMSyncReader2 *iface,
        WORD stream_number, DWORD *output)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);

    struct wm_stream *stream;

    TRACE("reader %p, stream_number %u, output %p.\n", reader, stream_number, output);

    if (!output)
        return E_INVALIDARG;

    EnterCriticalSection(&reader->cs);

    if (!(stream = wm_reader_get_stream_by_stream_number(reader, stream_number)))
    {
        LeaveCriticalSection(&reader->cs);
        return NS_E_INVALID_REQUEST;
    }

    *output = stream->output;

    LeaveCriticalSection(&reader->cs);
    return S_OK;
}

static HRESULT WINAPI reader_GetOutputProps(IWMSyncReader2 *iface,
        DWORD output, IWMOutputMediaProps **props)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct wm_stream *stream;

    TRACE("reader %p, output %lu, props %p.\n", reader, output, props);

    EnterCriticalSection(&reader->cs);

    if (!(stream = get_stream_by_output_number(reader, output)))
    {
        LeaveCriticalSection(&reader->cs);
        return E_INVALIDARG;
    }

    *props = output_props_create(&stream->format, stream->index + 1);
    LeaveCriticalSection(&reader->cs);
    return *props ? S_OK : E_OUTOFMEMORY;
}

/* The caller must hold the lock of the reader. */
static HRESULT find_output_setting(struct wm_reader *reader, DWORD output, const WCHAR *name,
        struct wm_stream **stream, unsigned int *index)
{
    DWORD flag;

    if (!reader->wg_parser)
        return E_UNEXPECTED;

    for (*index = 0; *index < ARRAY_SIZE(output_settings); ++*index)
    {
        if (!wcscmp(name, output_settings[*index].name))
            break;
    }
    if (*index == ARRAY_SIZE(output_settings))
    {
        WARN("Unknown setting %s.\n", debugstr_w(name));
        return E_INVALIDARG;
    }
    if (output_settings[*index].flags & OUTPUT_SETTING_ASYNC)
        return NS_E_INVALID_REQUEST;

    if (!(*stream = get_stream_by_output_number(reader, output)))
        return E_INVALIDARG;
    flag = (*stream)->format.major_type == WG_MAJOR_TYPE_VIDEO ? OUTPUT_SETTING_VIDEO : OUTPUT_SETTING_AUDIO;
    return output_settings[*index].flags & flag ? S_OK : E_INVALIDARG;
}

static HRESULT WINAPI reader_GetOutputSetting(IWMSyncReader2 *iface, DWORD output_num, const WCHAR *name,
        WMT_ATTR_DATATYPE *type, BYTE *value, WORD *length)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct wm_stream *stream;
    unsigned int index;
    WORD size, capacity;
    HRESULT hr;

    TRACE("reader %p, output %lu, name %s, type %p, value %p, length %p.\n",
            reader, output_num, debugstr_w(name), type, value, length);

    if (!name || !type || !length)
        return E_INVALIDARG;

    EnterCriticalSection(&reader->cs);

    if (SUCCEEDED(hr = find_output_setting(reader, output_num, name, &stream, &index)))
        hr = output_settings[index].get_hr;
    if (SUCCEEDED(hr))
    {
        size = output_settings[index].type == WMT_TYPE_WORD ? sizeof(WORD) : sizeof(DWORD);
        capacity = *length;
        *length = size;
        if (value && capacity < size)
        {
            hr = ASF_E_BUFFERTOOSMALL;
        }
        else
        {
            *type = output_settings[index].type;
            if (value)
                memcpy(value, &stream->settings[index], size);
        }
    }

    LeaveCriticalSection(&reader->cs);
    return hr;
}

static HRESULT WINAPI reader_GetReadStreamSamples(IWMSyncReader2 *iface, WORD stream_number, BOOL *compressed)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct wm_stream *stream;

    TRACE("reader %p, stream_number %u, compressed %p.\n", reader, stream_number, compressed);

    EnterCriticalSection(&reader->cs);

    if (!(stream = wm_reader_get_stream_by_stream_number(reader, stream_number)))
    {
        LeaveCriticalSection(&reader->cs);
        return E_INVALIDARG;
    }

    *compressed = stream->read_compressed;

    LeaveCriticalSection(&reader->cs);
    return S_OK;
}

static HRESULT WINAPI reader_GetStreamNumberForOutput(IWMSyncReader2 *iface,
        DWORD output, WORD *stream_number)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);

    struct wm_stream *stream;

    TRACE("reader %p, output %lu, stream_number %p.\n", reader, output, stream_number);

    if (!stream_number)
        return E_INVALIDARG;

    EnterCriticalSection(&reader->cs);

    if (!(stream = get_stream_by_output_number(reader, output)))
    {
        LeaveCriticalSection(&reader->cs);
        return E_INVALIDARG;
    }

    *stream_number = stream->index + 1;

    LeaveCriticalSection(&reader->cs);
    return S_OK;
}

static HRESULT WINAPI reader_GetStreamSelected(IWMSyncReader2 *iface,
        WORD stream_number, WMT_STREAM_SELECTION *selection)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct wm_stream *stream;

    TRACE("reader %p, stream_number %u, selection %p.\n", reader, stream_number, selection);

    EnterCriticalSection(&reader->cs);

    if (!(stream = wm_reader_get_stream_by_stream_number(reader, stream_number)))
    {
        LeaveCriticalSection(&reader->cs);
        return E_INVALIDARG;
    }

    *selection = stream->selection;

    LeaveCriticalSection(&reader->cs);
    return S_OK;
}

static HRESULT WINAPI reader_Open(IWMSyncReader2 *iface, const WCHAR *filename)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    LARGE_INTEGER size;
    HANDLE file;
    HRESULT hr;

    TRACE("reader %p, filename %s.\n", reader, debugstr_w(filename));

    if ((file = CreateFileW(filename, GENERIC_READ, FILE_SHARE_READ, NULL,
            OPEN_EXISTING, 0, NULL)) == INVALID_HANDLE_VALUE)
    {
        ERR("Failed to open %s, error %lu.\n", debugstr_w(filename), GetLastError());
        return HRESULT_FROM_WIN32(GetLastError());
    }

    if (!GetFileSizeEx(file, &size))
    {
        ERR("Failed to get the size of %s, error %lu.\n", debugstr_w(filename), GetLastError());
        CloseHandle(file);
        return HRESULT_FROM_WIN32(GetLastError());
    }

    wm_reader_lock_stream(reader);

    if (reader->wg_parser)
    {
        wm_reader_unlock_stream(reader);
        WARN("Stream is already open; returning E_UNEXPECTED.\n");
        CloseHandle(file);
        return E_UNEXPECTED;
    }

    reader->filename = wcsdup(filename);
    reader->file = file;
    reader->file_size = size.QuadPart;

    if (FAILED(hr = init_stream(reader)))
    {
        CloseHandle(reader->file);
        reader->file = NULL;
        free(reader->filename);
        reader->filename = NULL;
    }

    wm_reader_unlock_stream(reader);
    return hr;
}

static HRESULT WINAPI reader_OpenStream(IWMSyncReader2 *iface, IStream *stream)
{
    static const ULONG64 canary_size = 0xdeadbeeffeedcafe;
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    STATSTG stat;
    HRESULT hr;

    TRACE("reader %p, stream %p.\n", reader, stream);

    stat.cbSize.QuadPart = canary_size;
    if (FAILED(hr = IStream_Stat(stream, &stat, STATFLAG_NONAME)))
    {
        ERR("Failed to stat stream, hr %#lx.\n", hr);
        return hr;
    }

    if (stat.cbSize.QuadPart == canary_size)
    {
        /* Call of Juarez: Gunslinger implements IStream_Stat as an empty function returning S_OK, leaving
         * the output stat unchanged. Windows doesn't call IStream_Seek(_SEEK_END) and probably validates
         * the size against WMV file headers so the bigger cbSize doesn't change anything.
         * Such streams work as soon as the uninitialized cbSize is big enough which is usually the case
         * (if that is not the case Windows will favour shorter cbSize). */
        static const LARGE_INTEGER zero = { 0 };
        ULARGE_INTEGER pos = { .QuadPart = canary_size };

        if (SUCCEEDED(hr = IStream_Seek(stream, zero, STREAM_SEEK_END, &pos)))
            IStream_Seek(stream, zero, STREAM_SEEK_SET, NULL);
        stat.cbSize.QuadPart = pos.QuadPart == canary_size ? 0 : pos.QuadPart;
        ERR("IStream_Stat did not fill the stream size, size from _Seek %I64u.\n", stat.cbSize.QuadPart);
    }

    wm_reader_lock_stream(reader);

    if (reader->wg_parser)
    {
        wm_reader_unlock_stream(reader);
        WARN("Stream is already open; returning E_UNEXPECTED.\n");
        return E_UNEXPECTED;
    }

    IStream_AddRef(reader->source_stream = stream);
    reader->file_size = stat.cbSize.QuadPart;

    if (FAILED(hr = init_stream(reader)))
    {
        IStream_Release(stream);
        reader->source_stream = NULL;
    }

    wm_reader_unlock_stream(reader);
    return hr;
}

/* Tells whether SetOutputProps can give this format on the stream. */
static HRESULT check_output_format(struct wm_stream *stream, const struct wg_format *format)
{
    struct wg_format pref_format;
    HRESULT hr = S_OK;
    int i;

    wg_parser_stream_get_current_format(stream->wg_stream, &pref_format);
    if (pref_format.major_type != format->major_type)
    {
        /* R.U.S.E sets the type of the wrong stream, apparently by accident. */
        if (format->major_type == WG_MAJOR_TYPE_VIDEO)
            hr = ASF_E_BADMEDIATYPE;
        else
            hr = NS_E_INCOMPATIBLE_FORMAT;
    }
    else switch (pref_format.major_type)
    {
        case WG_MAJOR_TYPE_AUDIO:
            if (format->u.audio.format == WG_AUDIO_FORMAT_UNKNOWN)
                hr = NS_E_AUDIO_CODEC_NOT_INSTALLED;
            else if (format->u.audio.channels > pref_format.u.audio.channels)
                hr = NS_E_AUDIO_CODEC_NOT_INSTALLED;
            break;

        case WG_MAJOR_TYPE_VIDEO:
            for (i = 0; i < ARRAY_SIZE(video_formats); ++i)
                if (format->u.video.format == video_formats[i])
                    break;
            if (i == ARRAY_SIZE(video_formats))
                hr = NS_E_INVALID_OUTPUT_FORMAT;
            else if (pref_format.u.video.width != format->u.video.width)
                hr = NS_E_INVALID_OUTPUT_FORMAT;
            else if (abs(pref_format.u.video.height) != abs(format->u.video.height))
                hr = NS_E_INVALID_OUTPUT_FORMAT;
            break;

        default:
            hr = NS_E_INCOMPATIBLE_FORMAT;
            break;
    }

    return hr;
}

static HRESULT WINAPI reader_SetOutputProps(IWMSyncReader2 *iface, DWORD output, IWMOutputMediaProps *props_iface)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct output_props *props = unsafe_impl_from_IWMOutputMediaProps(props_iface);
    struct wg_format format;
    struct wm_stream *stream;
    HRESULT hr;

    TRACE("reader %p, output %lu, props_iface %p.\n", reader, output, props_iface);

    strmbase_dump_media_type(&props->mt);

    if (!amt_to_wg_format(&props->mt, &format))
    {
        ERR("Failed to convert media type to winegstreamer format.\n");
        return E_FAIL;
    }

    ReleaseSemaphore(reader->read_sem, 1, NULL);
    wm_reader_lock_stream(reader);

    if (!(stream = get_stream_by_output_number(reader, output)))
    {
        hr = E_INVALIDARG;
        goto out;
    }

    hr = check_output_format(stream, &format);
    if (FAILED(hr))
    {
        WARN("Unsupported media type, returning %#lx.\n", hr);
        goto out;
    }

    stream->format = format;
    wg_parser_stream_enable(stream->wg_stream, &format);

    /* Re-decode any buffers that might have been generated with the old format.
     *
     * FIXME: Seeking in-place will cause some buffers to be dropped.
     * Unfortunately, we can't really store the last received PTS and seek there
     * either: since seeks are inexact and we aren't guaranteed to receive
     * samples in order, some buffers might be duplicated or dropped anyway.
     * In order to really seamlessly allow for format changes, we need
     * cooperation from each individual GStreamer stream, to be able to tell
     * upstream exactly which buffers they need resent...
     *
     * In all likelihood this function is being called not mid-stream but rather
     * while setting the stream up, before consuming any events. Accordingly
     * let's just seek back to the beginning. */
    wg_parser_stream_seek(reader->streams[0].wg_stream, 1.0, reader->start_time, 0,
            AM_SEEKING_AbsolutePositioning, AM_SEEKING_NoPositioning);

out:
    wm_reader_unlock_stream(reader);
    if (WaitForSingleObject(reader->read_sem, INFINITE) != WAIT_OBJECT_0)
        ERR("Failed to wait for read thread to pause.\n");
    return hr;
}

HRESULT WINAPI winegstreamer_try_output_props(IWMSyncReader2 *iface, DWORD output, IWMOutputMediaProps *props_iface)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct output_props *props = unsafe_impl_from_IWMOutputMediaProps(props_iface);
    struct wg_format format;
    struct wm_stream *stream;
    HRESULT hr;

    TRACE("reader %p, output %lu, props_iface %p.\n", reader, output, props_iface);

    if (props)
        strmbase_dump_media_type(&props->mt);

    /* The read thread holds the lock while it waits for data. */
    ReleaseSemaphore(reader->read_sem, 1, NULL);
    EnterCriticalSection(&reader->cs);

    if (!reader->wg_parser)
        hr = E_UNEXPECTED;
    else if (!props || !(stream = get_stream_by_output_number(reader, output)))
        hr = E_INVALIDARG;
    else if (!amt_to_wg_format(&props->mt, &format))
        hr = E_FAIL;
    else
        hr = check_output_format(stream, &format);

    LeaveCriticalSection(&reader->cs);
    if (WaitForSingleObject(reader->read_sem, INFINITE) != WAIT_OBJECT_0)
        ERR("Failed to wait for read thread to pause.\n");
    return hr;
}

static HRESULT WINAPI reader_SetOutputSetting(IWMSyncReader2 *iface, DWORD output,
        const WCHAR *name, WMT_ATTR_DATATYPE type, const BYTE *value, WORD size)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct wm_stream *stream;
    unsigned int index;
    DWORD data = 0;
    HRESULT hr;

    TRACE("reader %p, output %lu, name %s, type %#x, value %p, size %u.\n",
            reader, output, debugstr_w(name), type, value, size);

    if (!name || !value)
        return E_INVALIDARG;

    wm_reader_lock_stream(reader);

    if (SUCCEEDED(hr = find_output_setting(reader, output, name, &stream, &index)))
    {
        if ((output_settings[index].flags & OUTPUT_SETTING_READONLY) || type != output_settings[index].type
                || size != (type == WMT_TYPE_WORD ? sizeof(WORD) : sizeof(DWORD)))
        {
            hr = E_INVALIDARG;
        }
        else
        {
            memcpy(&data, value, size);
            stream->settings[index] = data;
        }
    }

    wm_reader_unlock_stream(reader);
    return hr;
}

static HRESULT WINAPI reader_SetRange(IWMSyncReader2 *iface, QWORD start, LONGLONG duration)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    WORD i;

    TRACE("reader %p, start %I64u, duration %I64d.\n", reader, start, duration);

    ReleaseSemaphore(reader->read_sem, 1, NULL);
    wm_reader_lock_stream(reader);

    reader->start_time = start;

    wg_parser_stream_seek(reader->streams[0].wg_stream, 1.0, start, start + duration,
            AM_SEEKING_AbsolutePositioning, duration ? AM_SEEKING_AbsolutePositioning : AM_SEEKING_NoPositioning);

    for (i = 0; i < reader->stream_count; ++i)
        reader->streams[i].eos = false;

    wm_reader_unlock_stream(reader);
    if (WaitForSingleObject(reader->read_sem, INFINITE) != WAIT_OBJECT_0)
        ERR("Failed to wait for read thread to pause.\n");
    return S_OK;
}

static HRESULT WINAPI reader_SetRangeByFrame(IWMSyncReader2 *iface, WORD stream_num, QWORD frame_num,
        LONGLONG frames)
{
    struct wm_reader *This = impl_from_IWMSyncReader2(iface);
    FIXME("(%p)->(%d %s %s): stub!\n", This, stream_num, wine_dbgstr_longlong(frame_num), wine_dbgstr_longlong(frames));
    return E_NOTIMPL;
}

static HRESULT WINAPI reader_SetReadStreamSamples(IWMSyncReader2 *iface, WORD stream_number, BOOL compressed)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct wm_stream *stream;

    TRACE("reader %p, stream_index %u, compressed %d.\n", reader, stream_number, compressed);

    wm_reader_lock_stream(reader);

    if (!(stream = wm_reader_get_stream_by_stream_number(reader, stream_number)))
    {
        wm_reader_unlock_stream(reader);
        return E_INVALIDARG;
    }

    stream->read_compressed = compressed;
    reinit_stream(reader, compressed);

    wm_reader_unlock_stream(reader);
    return S_OK;
}

static HRESULT WINAPI reader_SetStreamsSelected(IWMSyncReader2 *iface,
        WORD count, WORD *stream_numbers, WMT_STREAM_SELECTION *selections)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct wm_stream *stream;
    WORD i;

    TRACE("reader %p, count %u, stream_numbers %p, selections %p.\n",
            reader, count, stream_numbers, selections);

    if (!count)
        return E_INVALIDARG;

    ReleaseSemaphore(reader->read_sem, 1, NULL);
    wm_reader_lock_stream(reader);

    for (i = 0; i < count; ++i)
    {
        if (!(stream = wm_reader_get_stream_by_stream_number(reader, stream_numbers[i])))
        {
            wm_reader_unlock_stream(reader);
            WARN("Invalid stream number %u; returning NS_E_INVALID_REQUEST.\n", stream_numbers[i]);
            if (WaitForSingleObject(reader->read_sem, INFINITE) != WAIT_OBJECT_0)
                ERR("Failed to wait for read thread to pause.\n");
            return NS_E_INVALID_REQUEST;
        }
    }

    for (i = 0; i < count; ++i)
    {
        stream = wm_reader_get_stream_by_stream_number(reader, stream_numbers[i]);
        stream->selection = selections[i];
        if (selections[i] == WMT_OFF)
        {
            TRACE("Disabling stream %u.\n", stream_numbers[i]);
            wg_parser_stream_disable(stream->wg_stream);
        }
        else
        {
            if (selections[i] != WMT_ON)
                FIXME("Ignoring selection %#x for stream %u; treating as enabled.\n",
                        selections[i], stream_numbers[i]);
            TRACE("Enabling stream %u.\n", stream_numbers[i]);
            if (stream->read_compressed)
            {
                struct wg_format format;
                wg_parser_stream_get_current_format(stream->wg_stream, &format);
                wg_parser_stream_enable(stream->wg_stream, &format);
            }
            else
            {
                wg_parser_stream_enable(stream->wg_stream, &stream->format);
            }
        }
    }

    wm_reader_unlock_stream(reader);
    if (WaitForSingleObject(reader->read_sem, INFINITE) != WAIT_OBJECT_0)
        ERR("Failed to wait for read thread to pause.\n");
    return S_OK;
}

static HRESULT WINAPI reader_SetRangeByTimecode(IWMSyncReader2 *iface, WORD stream_num,
        WMT_TIMECODE_EXTENSION_DATA *start, WMT_TIMECODE_EXTENSION_DATA *end)
{
    struct wm_reader *This = impl_from_IWMSyncReader2(iface);
    FIXME("(%p)->(%u %p %p): stub!\n", This, stream_num, start, end);
    return E_NOTIMPL;
}

static HRESULT WINAPI reader_SetRangeByFrameEx(IWMSyncReader2 *iface, WORD stream_num, QWORD frame_num,
        LONGLONG frames_to_read, QWORD *starttime)
{
    struct wm_reader *This = impl_from_IWMSyncReader2(iface);
    FIXME("(%p)->(%u %s %s %p): stub!\n", This, stream_num, wine_dbgstr_longlong(frame_num),
          wine_dbgstr_longlong(frames_to_read), starttime);
    return E_NOTIMPL;
}

static HRESULT WINAPI reader_SetAllocateForOutput(IWMSyncReader2 *iface, DWORD output, IWMReaderAllocatorEx *allocator)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct wm_stream *stream;

    TRACE("reader %p, output %lu, allocator %p.\n", reader, output, allocator);

    wm_reader_lock_stream(reader);

    if (!(stream = get_stream_by_output_number(reader, output)))
    {
        wm_reader_unlock_stream(reader);
        return E_INVALIDARG;
    }

    if (stream->output_allocator)
        IWMReaderAllocatorEx_Release(stream->output_allocator);
    if ((stream->output_allocator = allocator))
        IWMReaderAllocatorEx_AddRef(stream->output_allocator);

    wm_reader_unlock_stream(reader);
    return S_OK;
}

static HRESULT WINAPI reader_GetAllocateForOutput(IWMSyncReader2 *iface, DWORD output, IWMReaderAllocatorEx **allocator)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct wm_stream *stream;

    TRACE("reader %p, output %lu, allocator %p.\n", reader, output, allocator);

    if (!allocator)
        return E_INVALIDARG;

    EnterCriticalSection(&reader->cs);

    if (!(stream = get_stream_by_output_number(reader, output)))
    {
        LeaveCriticalSection(&reader->cs);
        return E_INVALIDARG;
    }

    if ((*allocator = stream->output_allocator))
        IWMReaderAllocatorEx_AddRef(*allocator);

    LeaveCriticalSection(&reader->cs);
    return S_OK;
}

static HRESULT WINAPI reader_SetAllocateForStream(IWMSyncReader2 *iface, DWORD stream_number, IWMReaderAllocatorEx *allocator)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct wm_stream *stream;

    TRACE("reader %p, stream_number %lu, allocator %p.\n", reader, stream_number, allocator);

    wm_reader_lock_stream(reader);

    if (!(stream = wm_reader_get_stream_by_stream_number(reader, stream_number)))
    {
        wm_reader_unlock_stream(reader);
        return E_INVALIDARG;
    }

    if (stream->stream_allocator)
        IWMReaderAllocatorEx_Release(stream->stream_allocator);
    if ((stream->stream_allocator = allocator))
        IWMReaderAllocatorEx_AddRef(stream->stream_allocator);

    wm_reader_unlock_stream(reader);
    return S_OK;
}

static HRESULT WINAPI reader_GetAllocateForStream(IWMSyncReader2 *iface, DWORD stream_number, IWMReaderAllocatorEx **allocator)
{
    struct wm_reader *reader = impl_from_IWMSyncReader2(iface);
    struct wm_stream *stream;

    TRACE("reader %p, stream_number %lu, allocator %p.\n", reader, stream_number, allocator);

    if (!allocator)
        return E_INVALIDARG;

    EnterCriticalSection(&reader->cs);

    if (!(stream = wm_reader_get_stream_by_stream_number(reader, stream_number)))
    {
        LeaveCriticalSection(&reader->cs);
        return E_INVALIDARG;
    }

    if ((*allocator = stream->stream_allocator))
        IWMReaderAllocatorEx_AddRef(*allocator);

    LeaveCriticalSection(&reader->cs);
    return S_OK;
}

static const IWMSyncReader2Vtbl reader_vtbl =
{
    reader_QueryInterface,
    reader_AddRef,
    reader_Release,
    reader_Open,
    reader_Close,
    reader_SetRange,
    reader_SetRangeByFrame,
    reader_GetNextSample,
    reader_SetStreamsSelected,
    reader_GetStreamSelected,
    reader_SetReadStreamSamples,
    reader_GetReadStreamSamples,
    reader_GetOutputSetting,
    reader_SetOutputSetting,
    reader_GetOutputCount,
    reader_GetOutputProps,
    reader_SetOutputProps,
    reader_GetOutputFormatCount,
    reader_GetOutputFormat,
    reader_GetOutputNumberForStream,
    reader_GetStreamNumberForOutput,
    reader_GetMaxOutputSampleSize,
    reader_GetMaxStreamSampleSize,
    reader_OpenStream,
    reader_SetRangeByTimecode,
    reader_SetRangeByFrameEx,
    reader_SetAllocateForOutput,
    reader_GetAllocateForOutput,
    reader_SetAllocateForStream,
    reader_GetAllocateForStream
};

HRESULT WINAPI winegstreamer_create_wm_sync_reader(IUnknown *outer, void **out)
{
    struct wm_reader *object;

    TRACE("out %p.\n", out);

    if (!init_gstreamer())
        return E_FAIL;

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;

    object->IUnknown_inner.lpVtbl = &unknown_inner_vtbl;
    object->IWMSyncReader2_iface.lpVtbl = &reader_vtbl;
    object->IWMHeaderInfo3_iface.lpVtbl = &header_info_vtbl;
    object->IWMLanguageList_iface.lpVtbl = &language_list_vtbl;
    object->IWMPacketSize2_iface.lpVtbl = &packet_size_vtbl;
    object->IWMProfile3_iface.lpVtbl = &profile_vtbl;
    object->IWMReaderPlaylistBurn_iface.lpVtbl = &playlist_vtbl;
    object->IWMReaderTimecode_iface.lpVtbl = &timecode_vtbl;
    object->outer = outer ? outer : &object->IUnknown_inner;
    object->refcount = 1;

    InitializeCriticalSectionEx(&object->stream_cs, 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO);
    object->stream_cs.DebugInfo->Spare[0] = (DWORD_PTR)(__FILE__ ": reader.stream_cs");
    InitializeCriticalSectionEx(&object->cs, 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO);
    object->cs.DebugInfo->Spare[0] = (DWORD_PTR)(__FILE__ ": reader.cs");
    InitializeCriticalSectionEx(&object->shutdown_cs, 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO);
    object->shutdown_cs.DebugInfo->Spare[0] = (DWORD_PTR)(__FILE__ ": reader.shutdown_cs");

    TRACE("Created reader %p.\n", object);
    *out = outer ? (void *)&object->IUnknown_inner : (void *)&object->IWMSyncReader2_iface;
    return S_OK;
}
