/*
 * PROJECT:     LiberNT Windows Media reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Advanced Systems Format container parser
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

#include "windef.h"
#include "winbase.h"

#define ASF_MAX_STREAMS 127

enum asf_stream_kind
{
    ASF_STREAM_OTHER,
    ASF_STREAM_AUDIO,
    ASF_STREAM_VIDEO,
};

struct asf_stream_props
{
    WORD number;
    enum asf_stream_kind kind;
    GUID type;
    BYTE *type_data;
    DWORD type_data_size;
    BOOL encrypted;

    BYTE spread_span;
    WORD spread_packet_size;
    WORD spread_chunk_size;

    BOOL has_extended;
    UINT64 start_time;
    UINT64 end_time;
    DWORD data_bitrate;
    DWORD max_object_size;
    WORD language_index;
    UINT64 avg_time_per_frame;
    WORD duration_extension_index;
    WORD extension_count;
    WORD extension_sizes[16];
};

struct asf_codec_entry
{
    WORD type;
    WCHAR *name;
    WCHAR *description;
    BYTE *info;
    WORD info_size;
};

/* In the order in which they are listed */
enum asf_attribute_source
{
    ASF_SOURCE_DESCRIPTION,
    ASF_SOURCE_EXTENDED,
    ASF_SOURCE_LIBRARY,
};

enum asf_attribute_layout
{
    ASF_LAYOUT_PLAIN,
    ASF_LAYOUT_STRING_PAIR,
    ASF_LAYOUT_PICTURE,
};

struct asf_attribute
{
    WCHAR *name;
    WORD type; /* WMT_ATTR_DATATYPE */
    enum asf_attribute_source source;
    enum asf_attribute_layout layout;
    BYTE *data;
    DWORD size;
    /* Only the methods that were added with IWMHeaderInfo3 list it */
    BOOL hidden;
};

struct asf_file
{
    UINT64 file_size;
    UINT64 creation_date;
    UINT64 packet_count;
    UINT64 play_duration;
    UINT64 send_duration;
    UINT64 preroll;
    DWORD flags;
    DWORD packet_size;
    DWORD max_bitrate;

    UINT64 header_size;
    UINT64 data_offset;
    UINT64 data_packets;

    struct asf_stream_props *streams;
    unsigned int stream_count;

    WCHAR **languages;
    WORD language_count;

    struct asf_codec_entry *codecs;
    DWORD codec_count;

    struct asf_attribute *attributes;
    unsigned int attribute_count;
    unsigned int attribute_capacity;
};

#define ASF_FILE_FLAG_BROADCAST 0x1
#define ASF_FILE_FLAG_SEEKABLE  0x2

struct asf_payload
{
    WORD stream_number;
    BOOL key_frame;
    DWORD object_number;
    DWORD object_offset;
    DWORD object_size;
    DWORD presentation_time;
    BOOL has_presentation_time;
    const BYTE *replicated;
    DWORD replicated_size;
    const BYTE *data;
    DWORD size;
};

typedef HRESULT (*asf_read_callback)(void *context, UINT64 offset, void *buffer, UINT32 size);
typedef void (*asf_payload_callback)(void *context, const struct asf_payload *payload);

HRESULT asf_parse_header(struct asf_file *file, asf_read_callback read, void *context, UINT64 file_size);
void asf_free_file(struct asf_file *file);

const struct asf_stream_props *asf_find_stream(const struct asf_file *file, WORD number);

HRESULT asf_parse_packet(const struct asf_file *file, const BYTE *packet, DWORD size,
        asf_payload_callback callback, void *context);

BOOL asf_get_sample_duration(const struct asf_stream_props *stream, const BYTE *replicated,
        DWORD replicated_size, DWORD *duration_ms);

HRESULT asf_add_attribute(struct asf_file *file, enum asf_attribute_source source, const WCHAR *name,
        WORD type, enum asf_attribute_layout layout, const void *data, DWORD size);
HRESULT asf_add_string(struct asf_file *file, enum asf_attribute_source source,
        const WCHAR *name, const WCHAR *value);
HRESULT asf_add_string_pair(struct asf_file *file, enum asf_attribute_source source,
        const WCHAR *name, const WCHAR *first, const WCHAR *second);
HRESULT asf_add_picture(struct asf_file *file, enum asf_attribute_source source, BYTE picture_type,
        const WCHAR *mime_type, const WCHAR *description, const void *picture, DWORD picture_size);
const struct asf_attribute *asf_find_attribute(const struct asf_file *file, const WCHAR *name);
/* To be called once all attributes were added */
void asf_finish_attributes(struct asf_file *file);
void asf_free_attributes(struct asf_file *file);
/* The buffer has to hold the size of the attribute, and the pointers in the copy point into it */
void asf_copy_attribute(const struct asf_attribute *attribute, BYTE *buffer);

/* Adds what the ID3 tags of an MPEG audio file say */
HRESULT id3_read_tags(struct asf_file *file, asf_read_callback read, void *context, UINT64 file_size);
