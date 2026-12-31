/*
 * PROJECT:     LiberNT Windows Media reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Attributes that are stored in a file, such as its title
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#include "asf.h"

#include <stdlib.h>
#include <string.h>

#include "wmsdkidl.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wmvcore);

/* Attributes are looked up one by one, so a broken file must not be able to define too many */
#define MAX_ATTRIBUTES 4096

/* Structured values are a packed structure with pointers to the data that follows it.
 * They are kept with offsets, which asf_copy_attribute() turns into pointers. */
static const struct
{
    DWORD header_size;
    unsigned int pointer_count;
    DWORD pointers[3];
}
layouts[] =
{
    [ASF_LAYOUT_PLAIN] = {0, 0},
    /* WM_USER_TEXT and WM_USER_WEB_URL: two strings */
    [ASF_LAYOUT_STRING_PAIR] = {2 * sizeof(void *), 2, {0, sizeof(void *)}},
    /* WM_PICTURE: type string, picture type, description, size and data */
    [ASF_LAYOUT_PICTURE] =
    {
        3 * sizeof(void *) + 1 + sizeof(DWORD), 3,
        {0, sizeof(void *) + 1, 2 * sizeof(void *) + 1 + sizeof(DWORD)}
    },
};

static DWORD string_size(const WCHAR *string)
{
    return (wcslen(string) + 1) * sizeof(WCHAR);
}

HRESULT asf_add_attribute(struct asf_file *file, enum asf_attribute_source source, const WCHAR *name,
        WORD type, enum asf_attribute_layout layout, const void *data, DWORD size)
{
    struct asf_attribute *attribute;
    unsigned int i;

    if (file->attribute_count == MAX_ATTRIBUTES)
    {
        WARN("Too many attributes, ignoring %s.\n", debugstr_w(name));
        return S_OK;
    }

    if (file->attribute_count == file->attribute_capacity)
    {
        unsigned int capacity = max(file->attribute_capacity * 2, 16);

        if (!(attribute = realloc(file->attributes, capacity * sizeof(*attribute))))
            return E_OUTOFMEMORY;
        file->attributes = attribute;
        file->attribute_capacity = capacity;
    }

    /* Native lists the objects of a file in a fixed order */
    for (i = file->attribute_count; i && file->attributes[i - 1].source > source; --i)
        ;
    attribute = &file->attributes[i];
    memmove(attribute + 1, attribute, (file->attribute_count - i) * sizeof(*attribute));
    memset(attribute, 0, sizeof(*attribute));
    ++file->attribute_count;

    attribute->source = source;
    attribute->type = type;
    attribute->layout = layout;
    if (!(attribute->name = wcsdup(name)) || !(attribute->data = malloc(max(size, 1))))
    {
        free(attribute->name);
        memmove(attribute, attribute + 1, (--file->attribute_count - i) * sizeof(*attribute));
        return E_OUTOFMEMORY;
    }
    memcpy(attribute->data, data, size);
    attribute->size = size;
    return S_OK;
}

HRESULT asf_add_string(struct asf_file *file, enum asf_attribute_source source,
        const WCHAR *name, const WCHAR *value)
{
    return asf_add_attribute(file, source, name, WMT_TYPE_STRING, ASF_LAYOUT_PLAIN, value, string_size(value));
}

HRESULT asf_add_string_pair(struct asf_file *file, enum asf_attribute_source source,
        const WCHAR *name, const WCHAR *first, const WCHAR *second)
{
    const DWORD header_size = layouts[ASF_LAYOUT_STRING_PAIR].header_size;
    const DWORD first_size = string_size(first), second_size = string_size(second);
    const UINT_PTR offsets[2] = {header_size, header_size + first_size};
    HRESULT hr;
    BYTE *data;

    if (!(data = malloc(header_size + first_size + second_size)))
        return E_OUTOFMEMORY;
    memcpy(data, offsets, sizeof(offsets));
    memcpy(data + offsets[0], first, first_size);
    memcpy(data + offsets[1], second, second_size);

    hr = asf_add_attribute(file, source, name, WMT_TYPE_BINARY, ASF_LAYOUT_STRING_PAIR,
            data, header_size + first_size + second_size);
    free(data);
    return hr;
}

HRESULT asf_add_picture(struct asf_file *file, enum asf_attribute_source source, BYTE picture_type,
        const WCHAR *mime_type, const WCHAR *description, const void *picture, DWORD picture_size)
{
    const DWORD *pointers = layouts[ASF_LAYOUT_PICTURE].pointers;
    const DWORD header_size = layouts[ASF_LAYOUT_PICTURE].header_size;
    const DWORD mime_size = string_size(mime_type), description_size = string_size(description);
    const DWORD size = header_size + mime_size + description_size;
    const UINT_PTR offsets[3] = {header_size, header_size + mime_size, size};
    unsigned int i;
    HRESULT hr;
    BYTE *data;

    if (!(data = malloc(size + picture_size)))
        return E_OUTOFMEMORY;
    for (i = 0; i < ARRAY_SIZE(offsets); ++i)
        memcpy(data + pointers[i], &offsets[i], sizeof(offsets[i]));
    data[sizeof(void *)] = picture_type;
    memcpy(data + pointers[1] + sizeof(void *), &picture_size, sizeof(picture_size));
    memcpy(data + offsets[0], mime_type, mime_size);
    memcpy(data + offsets[1], description, description_size);
    memcpy(data + offsets[2], picture, picture_size);

    hr = asf_add_attribute(file, source, L"WM/Picture", WMT_TYPE_BINARY, ASF_LAYOUT_PICTURE,
            data, size + picture_size);
    free(data);
    return hr;
}

void asf_copy_attribute(const struct asf_attribute *attribute, BYTE *buffer)
{
    unsigned int i;

    memcpy(buffer, attribute->data, attribute->size);
    for (i = 0; i < layouts[attribute->layout].pointer_count; ++i)
    {
        BYTE *pointer = buffer + layouts[attribute->layout].pointers[i];
        UINT_PTR value;

        memcpy(&value, pointer, sizeof(value));
        value += (UINT_PTR)buffer;
        memcpy(pointer, &value, sizeof(value));
    }
}

const struct asf_attribute *asf_find_attribute(const struct asf_file *file, const WCHAR *name)
{
    unsigned int i;

    for (i = 0; i < file->attribute_count; ++i)
        if (!wcsicmp(file->attributes[i].name, name))
            return &file->attributes[i];
    return NULL;
}

void asf_finish_attributes(struct asf_file *file)
{
    unsigned int i;

    for (i = 0; i < file->attribute_count; ++i)
    {
        struct asf_attribute *attribute = &file->attributes[i];

        /* The older methods know neither this type nor sizes that need more than a WORD */
        attribute->hidden = attribute->source == ASF_SOURCE_LIBRARY
                || attribute->type == WMT_TYPE_GUID || attribute->size > 0xffff
                || asf_find_attribute(file, attribute->name) != attribute;
    }
}

void asf_free_attributes(struct asf_file *file)
{
    unsigned int i;

    for (i = 0; i < file->attribute_count; ++i)
    {
        free(file->attributes[i].name);
        free(file->attributes[i].data);
    }
    free(file->attributes);
}
