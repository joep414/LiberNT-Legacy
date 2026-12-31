/*
 * PROJECT:     LiberNT Media Foundation sources and sinks
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ASF header lookups of what the demuxer does not report
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <stdlib.h>
#include <string.h>

#include "mfsrcsnk_private.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(mfplat);

#define ASF_OBJECT_HEADER_SIZE 24
#define ASF_HEADER_OBJECT_SIZE 30
#define ASF_HEADER_MAX_SIZE 0x100000

static const GUID asf_header_object = {0x75b22630, 0x668e, 0x11cf, {0xa6, 0xd9, 0x00, 0xaa, 0x00, 0x62, 0xce, 0x6c}};
static const GUID asf_stream_properties_object = {0xb7dc0791, 0xa9b7, 0x11cf, {0x8e, 0xe6, 0x00, 0xc0, 0x0c, 0x20, 0x53, 0x65}};
static const GUID asf_header_extension_object = {0x5fbf03b5, 0xa92e, 0x11cf, {0x8e, 0xe3, 0x00, 0xc0, 0x0c, 0x20, 0x53, 0x65}};
static const GUID asf_language_list_object = {0x7c4346a9, 0xefe0, 0x4bfc, {0xb2, 0x29, 0x39, 0x3e, 0xde, 0x41, 0x5c, 0x85}};
static const GUID asf_extended_stream_properties_object = {0x14e6a5cb, 0xc672, 0x4332, {0x83, 0x99, 0xa9, 0x69, 0x52, 0x06, 0x5b, 0x5a}};

struct asf_stream_info
{
    const BYTE *language_list;
    UINT64 language_list_size;
    UINT stream_number;
    INT language_index;
    UINT64 frame_time;
};

static UINT16 asf_read_u16(const BYTE *data)
{
    return data[0] | (data[1] << 8);
}

static UINT64 asf_read_u64(const BYTE *data)
{
    UINT64 value = 0;
    int i;

    for (i = 7; i >= 0; i--)
        value = (value << 8) | data[i];
    return value;
}

static BOOL asf_next_object(const BYTE *data, UINT64 size, UINT64 *offset, const GUID **guid, UINT64 *object_size)
{
    UINT64 length;

    if (size - *offset < ASF_OBJECT_HEADER_SIZE)
        return FALSE;
    length = asf_read_u64(data + *offset + sizeof(GUID));
    if (length < ASF_OBJECT_HEADER_SIZE || length > size - *offset)
        return FALSE;

    *guid = (const GUID *)(data + *offset);
    *object_size = length;
    return TRUE;
}

static void asf_parse_extension_objects(const BYTE *data, UINT64 size, struct asf_stream_info *info)
{
    UINT64 offset = 0, object_size;
    const GUID *guid;

    for (; asf_next_object(data, size, &offset, &guid, &object_size); offset += object_size)
    {
        const BYTE *object = data + offset;

        if (IsEqualGUID(guid, &asf_language_list_object) && object_size >= ASF_OBJECT_HEADER_SIZE + 2)
        {
            info->language_list = object + ASF_OBJECT_HEADER_SIZE;
            info->language_list_size = object_size - ASF_OBJECT_HEADER_SIZE;
        }
        else if (IsEqualGUID(guid, &asf_extended_stream_properties_object) && object_size >= ASF_OBJECT_HEADER_SIZE + 52
                && asf_read_u16(object + ASF_OBJECT_HEADER_SIZE + 48) == info->stream_number)
        {
            info->language_index = asf_read_u16(object + ASF_OBJECT_HEADER_SIZE + 50);
            if (object_size >= ASF_OBJECT_HEADER_SIZE + 60)
                info->frame_time = asf_read_u64(object + ASF_OBJECT_HEADER_SIZE + 52);
        }
    }
}

static HRESULT asf_find_stream(const BYTE *data, UINT64 size, UINT index, struct asf_stream_info *info)
{
    UINT64 offset = ASF_HEADER_OBJECT_SIZE, object_size;
    UINT stream_index = 0;
    const GUID *guid;

    memset(info, 0, sizeof(*info));
    info->stream_number = -1;
    info->language_index = -1;

    for (; asf_next_object(data, size, &offset, &guid, &object_size); offset += object_size)
    {
        const BYTE *object = data + offset;

        if (IsEqualGUID(guid, &asf_stream_properties_object) && object_size >= ASF_OBJECT_HEADER_SIZE + 50
                && stream_index++ == index)
            info->stream_number = asf_read_u16(object + ASF_OBJECT_HEADER_SIZE + 48) & 0x7f;
    }

    /* TODO: map streams declared only inside Extended Stream Properties objects */
    if (info->stream_number == -1)
        return E_FAIL;

    offset = ASF_HEADER_OBJECT_SIZE;
    for (; asf_next_object(data, size, &offset, &guid, &object_size); offset += object_size)
    {
        if (IsEqualGUID(guid, &asf_header_extension_object) && object_size >= ASF_OBJECT_HEADER_SIZE + 22)
            asf_parse_extension_objects(data + offset + ASF_OBJECT_HEADER_SIZE + 22,
                    object_size - ASF_OBJECT_HEADER_SIZE - 22, info);
    }

    return S_OK;
}

static HRESULT asf_copy_language(const struct asf_stream_info *info, WCHAR *buffer, UINT buffer_size)
{
    UINT count, i, length;
    UINT64 entry;

    if (!info->language_list || info->language_index == -1)
        return E_FAIL;

    count = asf_read_u16(info->language_list);
    if ((UINT)info->language_index >= count)
        return E_FAIL;

    for (i = 0, entry = 2; i < count; i++)
    {
        if (entry >= info->language_list_size)
            return E_FAIL;
        length = info->language_list[entry];
        if (length > info->language_list_size - entry - 1)
            return E_FAIL;
        if (i == (UINT)info->language_index)
        {
            const BYTE *string = info->language_list + entry + 1;
            UINT chars = length / sizeof(WCHAR), j;

            if (chars >= buffer_size)
                chars = buffer_size - 1;
            for (j = 0; j < chars; j++)
                buffer[j] = asf_read_u16(string + j * sizeof(WCHAR));
            buffer[j] = 0;
            return buffer[0] ? S_OK : E_FAIL;
        }
        entry += 1 + length;
    }

    return E_FAIL;
}

/* The caller frees the header, and the stream keeps its position. */
static HRESULT asf_read_header(IMFByteStream *stream, BYTE **header, UINT64 *header_size)
{
    BYTE start[ASF_HEADER_OBJECT_SIZE], *data = NULL;
    QWORD position;
    UINT64 size;
    ULONG read;
    HRESULT hr;

    if (FAILED(hr = IMFByteStream_GetCurrentPosition(stream, &position)))
        return hr;

    if (SUCCEEDED(hr = IMFByteStream_SetCurrentPosition(stream, 0))
            && SUCCEEDED(hr = IMFByteStream_Read(stream, start, sizeof(start), &read)))
    {
        size = asf_read_u64(start + sizeof(GUID));
        if (read != sizeof(start) || !IsEqualGUID((const GUID *)start, &asf_header_object)
                || size < ASF_HEADER_OBJECT_SIZE || size > ASF_HEADER_MAX_SIZE)
            hr = E_FAIL;
        else if (!(data = malloc(size)))
            hr = E_OUTOFMEMORY;
        else
        {
            memcpy(data, start, sizeof(start));
            hr = IMFByteStream_Read(stream, data + sizeof(start), size - sizeof(start), &read);
            if (SUCCEEDED(hr) && read != size - sizeof(start))
                hr = E_FAIL;
        }
    }
    IMFByteStream_SetCurrentPosition(stream, position);

    if (FAILED(hr))
    {
        free(data);
        return hr;
    }
    *header = data;
    *header_size = size;
    return S_OK;
}

HRESULT asf_get_stream_language(IMFByteStream *stream, UINT index, WCHAR *buffer, UINT buffer_size)
{
    struct asf_stream_info info;
    UINT64 size;
    BYTE *data;
    HRESULT hr;

    if (!buffer_size)
        return E_INVALIDARG;
    if (FAILED(hr = asf_read_header(stream, &data, &size)))
        return hr;
    if (SUCCEEDED(hr = asf_find_stream(data, size, index, &info)))
        hr = asf_copy_language(&info, buffer, buffer_size);
    free(data);

    TRACE("index %u, hr %#lx, language %s\n", index, hr, SUCCEEDED(hr) ? debugstr_w(buffer) : "");
    return hr;
}

HRESULT asf_get_stream_frame_time(IMFByteStream *stream, UINT index, UINT64 *frame_time)
{
    struct asf_stream_info info;
    UINT64 size;
    BYTE *data;
    HRESULT hr;

    if (FAILED(hr = asf_read_header(stream, &data, &size)))
        return hr;
    if (SUCCEEDED(hr = asf_find_stream(data, size, index, &info)))
        hr = (*frame_time = info.frame_time) ? S_OK : E_FAIL;
    free(data);

    TRACE("index %u, hr %#lx, frame time %s\n", index, hr, wine_dbgstr_longlong(SUCCEEDED(hr) ? *frame_time : 0));
    return hr;
}
