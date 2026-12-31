/*
 * PROJECT:     LiberNT Windows Media reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ID3 tags of MPEG audio files
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 * NOTES:       Like native, reads tags of the versions 2.2 and 2.3, and takes
 *              what these do not say from a tag of version 1. Tags of version
 *              2.4 are ignored.
 */

#include "asf.h"

#include <stdlib.h>
#include <string.h>

#include "wmsdkidl.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wmvcore);

#define ID3_HEADER_SIZE     10
#define ID3_MAX_SIZE        (64 * 1024 * 1024)
#define ID3V1_SIZE          128

#define ID3_FLAG_UNSYNC     0x80
#define ID3_FLAG_EXTENDED   0x40

/* Compressed, encrypted, and with the number of a group in front of the data */
#define FRAME_FLAGS_FORMAT  0xe0

enum frame_kind
{
    FRAME_TEXT,         /* a string */
    FRAME_LIST,         /* strings that are separated by a slash */
    FRAME_GENRE,
    FRAME_TRACK,
    FRAME_LANGUAGE,
    FRAME_URL,
    FRAME_COMMENT,      /* language, description and text */
    FRAME_USER_TEXT,    /* description and text */
    FRAME_USER_URL,     /* description and link */
    FRAME_PICTURE,
    FRAME_RATING,
    FRAME_PRIVATE,
    FRAME_BINARY,
};

/* Frames without a name of their own are called ID3/ and their identifier */
static const struct frame_type
{
    char id[5];
    char short_id[4];   /* of version 2.2 */
    enum frame_kind kind;
    const WCHAR *name;
}
frame_types[] =
{
    {"TIT1", "TT1", FRAME_TEXT,      L"WM/ContentGroupDescription"},
    {"TIT2", "TT2", FRAME_TEXT,      L"Title"},
    {"TIT3", "TT3", FRAME_TEXT,      L"WM/SubTitle"},
    {"TPE1", "TP1", FRAME_LIST,      L"Author"},
    {"TPE2", "TP2", FRAME_TEXT,      L"WM/AlbumArtist"},
    {"TPE3", "TP3", FRAME_TEXT,      L"WM/Conductor"},
    {"TPE4", "TP4", FRAME_TEXT,      L"WM/ModifiedBy"},
    {"TALB", "TAL", FRAME_TEXT,      L"WM/AlbumTitle"},
    {"TCON", "TCO", FRAME_GENRE,     L"WM/Genre"},
    {"TYER", "TYE", FRAME_TEXT,      L"WM/Year"},
    {"TRCK", "TRK", FRAME_TRACK,     L"WM/Track"},
    {"TPOS", "TPA", FRAME_TEXT,      L"WM/PartOfSet"},
    {"TCOM", "TCM", FRAME_LIST,      L"WM/Composer"},
    {"TEXT", "TXT", FRAME_LIST,      L"WM/Writer"},
    {"TPUB", "TPB", FRAME_TEXT,      L"WM/Publisher"},
    {"TCOP", "TCR", FRAME_TEXT,      L"Copyright"},
    {"TENC", "TEN", FRAME_TEXT,      L"WM/EncodedBy"},
    {"TSSE", "TSS", FRAME_TEXT,      L"WM/EncodingSettings"},
    {"TBPM", "TBP", FRAME_TEXT,      L"WM/BeatsPerMinute"},
    {"TKEY", "TKE", FRAME_TEXT,      L"WM/InitialKey"},
    {"TLAN", "TLA", FRAME_LANGUAGE,  L"WM/Language"},
    {"TSRC", "TRC", FRAME_TEXT,      L"WM/ISRC"},
    {"TOPE", "TOA", FRAME_LIST,      L"WM/OriginalArtist"},
    {"TOAL", "TOT", FRAME_TEXT,      L"WM/OriginalAlbumTitle"},
    {"TORY", "TOR", FRAME_TEXT,      L"WM/OriginalReleaseYear"},
    {"TOLY", "TOL", FRAME_LIST,      L"WM/OriginalLyricist"},
    {"TOFN", "TOF", FRAME_TEXT,      L"WM/OriginalFilename"},
    {"TRSN", "",    FRAME_TEXT,      L"WM/RadioStationName"},
    {"TRSO", "",    FRAME_TEXT,      L"WM/RadioStationOwner"},
    {"TDLY", "TDY", FRAME_TEXT,      L"WM/PlaylistDelay"},
    {"TDAT", "TDA", FRAME_TEXT},
    {"TIME", "TIM", FRAME_TEXT},
    {"TRDA", "TRD", FRAME_TEXT},
    {"TSIZ", "TSI", FRAME_TEXT},
    {"TMED", "TMT", FRAME_TEXT},
    {"TFLT", "TFT", FRAME_TEXT},
    {"TOWN", "",    FRAME_TEXT},
    {"IPLS", "IPL", FRAME_TEXT},
    {"COMM", "COM", FRAME_COMMENT,   L"Description"},
    {"USLT", "ULT", FRAME_COMMENT,   L"WM/Lyrics"},
    {"TXXX", "TXX", FRAME_USER_TEXT, L"WM/Text"},
    {"WXXX", "WXX", FRAME_USER_URL,  L"WM/UserWebURL"},
    {"WCOP", "WCP", FRAME_URL,       L"CopyrightURL"},
    {"WOAF", "WAF", FRAME_URL,       L"WM/AudioFileURL"},
    {"WOAR", "WAR", FRAME_URL,       L"WM/AuthorURL"},
    {"WOAS", "WAS", FRAME_URL,       L"WM/AudioSourceURL"},
    {"WCOM", "WCM", FRAME_URL},
    {"WORS", "",    FRAME_URL},
    {"WPAY", "",    FRAME_URL},
    {"WPUB", "WPB", FRAME_URL},
    {"APIC", "PIC", FRAME_PICTURE,   L"WM/Picture"},
    {"POPM", "POP", FRAME_RATING,    L"WM/SharedUserRating"},
    {"PRIV", "",    FRAME_PRIVATE},
    {"MCDI", "MCI", FRAME_BINARY,    L"WM/MCDI"},
    {"UFID", "UFI", FRAME_BINARY},
    {"GEOB", "GEO", FRAME_BINARY},
    {"PCNT", "CNT", FRAME_BINARY},
    {"USER", "",    FRAME_BINARY},
    {"OWNE", "",    FRAME_BINARY},
    /* TODO: SYLT */
};

/* As native spells them, except for number 133, which it calls by its old derogatory name */
static const WCHAR *const genres[] =
{
    L"Blues", L"Classic Rock", L"Country", L"Dance", L"Disco", L"Funk",
    L"Grunge", L"Hip-Hop", L"Jazz", L"Metal", L"New Age", L"Oldies",
    L"Other", L"Pop", L"R&B", L"Rap", L"Reggae", L"Rock",
    L"Techno", L"Industrial", L"Alternative", L"Ska", L"Death Metal", L"Pranks",
    L"Soundtrack", L"Euro-Techno", L"Ambient", L"Trip-Hop", L"Vocal", L"Jazz+Funk",
    L"Fusion", L"Trance", L"Classical", L"Instrumental", L"Acid", L"House",
    L"Game", L"Sound Clip", L"Gospel", L"Noise", L"AlternRock", L"Bass",
    L"Soul", L"Punk", L"Space", L"Meditative", L"Instrumental Pop", L"Instrumental Rock",
    L"Ethnic", L"Gothic", L"Darkwave", L"Techno-Industrial", L"Electronic", L"Pop-Folk",
    L"Eurodance", L"Dream", L"Southern Rock", L"Comedy", L"Cult", L"Gangsta",
    L"Top 40", L"Christian Rap", L"Pop/Funk", L"Jungle", L"Native American", L"Cabaret",
    L"New Wave", L"Psychadelic", L"Rave", L"Showtunes", L"Trailer", L"Lo-Fi",
    L"Tribal", L"Acid Punk", L"Acid Jazz", L"Polka", L"Retro", L"Musical",
    L"Rock & Roll", L"Hard Rock", L"Folk", L"Folk-Rock", L"National Folk", L"Swing",
    L"Fast Fusion", L"Bebob", L"Latin", L"Revival", L"Celtic", L"Bluegrass",
    L"Avantgarde", L"Gothic Rock", L"Progressive Rock", L"Psychedelic Rock", L"Symphonic Rock", L"Slow Rock",
    L"Big Band", L"Chorus", L"Easy Listening", L"Acoustic", L"Humour", L"Speech",
    L"Chanson", L"Opera", L"Chamber Music", L"Sonata", L"Symphony", L"Booty Bass",
    L"Primus", L"Porn Groove", L"Satire", L"Slow Jam", L"Club", L"Tango",
    L"Samba", L"Folklore", L"Ballad", L"Power Ballad", L"Rhythmic Soul", L"Freestyle",
    L"Duet", L"Punk Rock", L"Drum Solo", L"A capella", L"Euro-House", L"Dance Hall",
    L"Goa", L"Drum & Bass", L"Club-House", L"Hardcore", L"Terror", L"Indie",
    L"BritPop", L"Afro-Punk", L"Polsk Punk", L"Beat", L"Christian Gangsta Rap", L"Heavy Metal",
    L"Black Metal", L"Crossover", L"Contemporary Christian", L"Christian Rock", L"Merengue", L"Salsa",
    L"Trash Metal", L"Anime", L"Jpop", L"Synthpop",
};

struct frame_data
{
    const BYTE *data;
    DWORD size;
};

static DWORD read_big_endian(const BYTE *data, unsigned int size)
{
    DWORD value = 0;

    while (size--)
        value = (value << 8) | *data++;
    return value;
}

/* Takes a string that ends with a null character or with the frame. Returns NULL without memory. */
static WCHAR *take_string(struct frame_data *frame, BYTE encoding)
{
    DWORD count = 0, i;
    WCHAR *string;

    if (encoding == 1)
    {
        const DWORD capacity = frame->size / sizeof(WCHAR);
        BOOL swapped = FALSE;

        if (!(string = malloc((capacity + 1) * sizeof(WCHAR))))
            return NULL;
        while (count < capacity && (frame->data[count * 2] || frame->data[count * 2 + 1]))
            ++count;
        for (i = 0; i < count; ++i)
            string[i] = frame->data[i * 2] | (frame->data[i * 2 + 1] << 8);

        i = count < capacity ? (count + 1) * sizeof(WCHAR) : frame->size;
        frame->data += i;
        frame->size -= i;

        if (count && (string[0] == 0xfeff || string[0] == 0xfffe))
        {
            swapped = string[0] == 0xfffe;
            memmove(string, string + 1, --count * sizeof(WCHAR));
        }
        for (i = 0; swapped && i < count; ++i)
            string[i] = (string[i] << 8) | (string[i] >> 8);
    }
    else
    {
        while (count < frame->size && frame->data[count])
            ++count;
        /* A character never needs more than one unit per byte */
        if (!(string = malloc((count + 1) * sizeof(WCHAR))))
            return NULL;
        i = count < frame->size ? count + 1 : count;
        count = count ? MultiByteToWideChar(CP_ACP, 0, (const char *)frame->data, count, string, count) : 0;
        frame->data += i;
        frame->size -= i;
    }

    string[count] = 0;
    return string;
}

static BOOL take_byte(struct frame_data *frame, BYTE *value)
{
    if (!frame->size)
        return FALSE;
    *value = *frame->data++;
    --frame->size;
    return TRUE;
}

static HRESULT add_string(struct asf_file *file, const WCHAR *name, const WCHAR *value)
{
    return asf_add_string(file, ASF_SOURCE_DESCRIPTION, name, value);
}

static HRESULT add_list(struct asf_file *file, const WCHAR *name, WCHAR *value)
{
    HRESULT hr = S_OK;
    WCHAR *end;

    while (SUCCEEDED(hr) && value)
    {
        if ((end = wcschr(value, '/')))
            *end++ = 0;
        hr = add_string(file, name, value);
        value = end;
    }
    return hr;
}

/* "(17)" is a number, which text can follow */
static HRESULT add_genre(struct asf_file *file, const WCHAR *name, const WCHAR *value)
{
    const WCHAR *genre = NULL, *rest;
    HRESULT hr;
    WCHAR *text, *end;
    size_t length;

    if (value[0] == '(')
    {
        if (!wcsncmp(value, L"(RX)", 4))
            genre = L"Remix";
        else if (!wcsncmp(value, L"(CR)", 4))
            genre = L"Cover";
        else if (value[1] >= '0' && value[1] <= '9')
        {
            unsigned long number = wcstoul(value + 1, &end, 10);

            if (*end == ')' && number < ARRAY_SIZE(genres))
                genre = genres[number];
            else if (!wcscmp(value, L"(255)"))
                genre = L""; /* No genre in tags of version 1 */
        }
    }
    if (!genre)
        return add_string(file, name, value);

    rest = wcschr(value, ')') + 1;
    if (!*rest || !wcscmp(rest, genre))
        return add_string(file, name, genre);

    length = wcslen(genre) + 1 + wcslen(rest) + 1;
    if (!(text = malloc(length * sizeof(WCHAR))))
        return E_OUTOFMEMORY;
    swprintf(text, length, L"%s %s", genre, rest);
    hr = add_string(file, name, text);
    free(text);
    return hr;
}

static HRESULT add_track(struct asf_file *file, const WCHAR *value)
{
    HRESULT hr = add_string(file, L"WM/Track", value);

    return FAILED(hr) ? hr : add_string(file, L"WM/TrackNumber", value);
}

/* The tag has a code of three letters, while the attribute has the usual one */
static HRESULT add_language(struct asf_file *file, const WCHAR *name, const WCHAR *value)
{
    WCHAR code[9];
    WORD language;

    for (language = 1; language < 0x100; ++language)
    {
        LCID locale = MAKELCID(MAKELANGID(language, SUBLANG_DEFAULT), SORT_DEFAULT);

        if (GetLocaleInfoW(locale, LOCALE_SISO639LANGNAME2, code, ARRAY_SIZE(code)) && !wcsicmp(code, value)
                && GetLocaleInfoW(locale, LOCALE_SISO639LANGNAME, code, ARRAY_SIZE(code)))
            return add_string(file, name, code);
    }
    return add_string(file, name, value);
}

static HRESULT add_two_strings(struct asf_file *file, const struct frame_type *type, struct frame_data *frame)
{
    WCHAR *first, *second = NULL;
    HRESULT hr = E_OUTOFMEMORY;
    BYTE encoding;

    if (!take_byte(frame, &encoding))
        return S_OK;
    if (type->kind == FRAME_COMMENT)
    {
        if (frame->size < 3)
            return S_OK;
        frame->data += 3;
        frame->size -= 3;
    }

    first = take_string(frame, encoding);
    if (first)
        second = take_string(frame, type->kind == FRAME_USER_URL ? 0 : encoding);
    if (second && type->kind == FRAME_COMMENT)
        hr = add_string(file, type->name, second);
    else if (second)
        hr = asf_add_string_pair(file, ASF_SOURCE_DESCRIPTION, type->name, first, second);
    free(first);
    free(second);
    return hr;
}

static HRESULT add_picture(struct asf_file *file, struct frame_data *frame, BOOL short_ids)
{
    WCHAR *mime_type, *description;
    struct frame_data format;
    HRESULT hr = E_OUTOFMEMORY;
    BYTE encoding, picture_type;

    if (!take_byte(frame, &encoding))
        return S_OK;
    if (!short_ids)
    {
        mime_type = take_string(frame, 0);
    }
    else
    {
        if (frame->size < 3)
            return S_OK;
        /* Three characters such as PNG, which native returns as they are */
        format.data = frame->data;
        format.size = 3;
        mime_type = take_string(&format, 0);
        frame->data += 3;
        frame->size -= 3;
    }
    if (!mime_type)
        return E_OUTOFMEMORY;

    if (!take_byte(frame, &picture_type))
    {
        free(mime_type);
        return S_OK;
    }
    if ((description = take_string(frame, encoding)))
        hr = asf_add_picture(file, ASF_SOURCE_DESCRIPTION, picture_type, mime_type, description,
                frame->data, frame->size);
    free(description);
    free(mime_type);
    return hr;
}

static HRESULT add_rating(struct asf_file *file, const WCHAR *name, struct frame_data *frame)
{
    DWORD rating;
    BYTE value;

    /* The mail address of the person who rated the file comes first */
    while (take_byte(frame, &value) && value)
        ;
    if (!take_byte(frame, &value))
        return S_OK;

    /* From 255 to 99 steps, where 196 stands for four stars */
    if (value == 196)
        rating = 75;
    else
        rating = value ? min(max((value * 25 + 32) / 64, 1), 99) : 0;
    return asf_add_attribute(file, ASF_SOURCE_DESCRIPTION, name, WMT_TYPE_DWORD, ASF_LAYOUT_PLAIN,
            &rating, sizeof(rating));
}

static HRESULT add_private(struct asf_file *file, const WCHAR *name, struct frame_data *frame)
{
    static const struct
    {
        const char *owner;
        const WCHAR *name;
        WMT_ATTR_DATATYPE type;
        DWORD size;
    }
    owners[] =
    {
        {"WM/MediaClassPrimaryID",   L"WM/MediaClassPrimaryID",   WMT_TYPE_GUID, sizeof(GUID)},
        {"WM/MediaClassSecondaryID", L"WM/MediaClassSecondaryID", WMT_TYPE_GUID, sizeof(GUID)},
        {"WM/WMContentID",           L"WM/WMContentID",           WMT_TYPE_GUID, sizeof(GUID)},
        {"WM/WMCollectionID",        L"WM/WMCollectionID",        WMT_TYPE_GUID, sizeof(GUID)},
        {"WM/WMCollectionGroupID",   L"WM/WMCollectionGroupID",   WMT_TYPE_GUID, sizeof(GUID)},
        {"WM/Provider",              L"WM/Provider",              WMT_TYPE_STRING},
        {"WM/UniqueFileIdentifier",  L"WM/UniqueFileIdentifier",  WMT_TYPE_STRING},
        {"WM/Mood",                  L"WM/Mood",                  WMT_TYPE_STRING},
        {"AverageLevel",             L"AverageLevel",             WMT_TYPE_DWORD, sizeof(DWORD)},
        {"PeakValue",                L"PeakValue",                WMT_TYPE_DWORD, sizeof(DWORD)},
    };
    struct frame_data value = *frame;
    unsigned int i;
    WCHAR *string;
    HRESULT hr;
    BYTE byte = 1;

    while (byte && take_byte(&value, &byte))
        ;

    for (i = 0; !byte && i < ARRAY_SIZE(owners); ++i)
    {
        if (strcmp((const char *)frame->data, owners[i].owner))
            continue;

        if (owners[i].type == WMT_TYPE_STRING)
        {
            if (!(string = take_string(&value, 1)))
                return E_OUTOFMEMORY;
            hr = add_string(file, owners[i].name, string);
            free(string);
            return hr;
        }
        if (value.size != owners[i].size)
            break;
        return asf_add_attribute(file, ASF_SOURCE_DESCRIPTION, owners[i].name, owners[i].type,
                ASF_LAYOUT_PLAIN, value.data, value.size);
    }

    return asf_add_attribute(file, ASF_SOURCE_DESCRIPTION, name, WMT_TYPE_BINARY, ASF_LAYOUT_PLAIN,
            frame->data, frame->size);
}

static HRESULT add_text(struct asf_file *file, const struct frame_type *type, const WCHAR *name,
        struct frame_data *frame)
{
    BYTE encoding = 0;
    WCHAR *value;
    HRESULT hr;

    if (type->kind != FRAME_URL && !take_byte(frame, &encoding))
        return S_OK;
    if (!(value = take_string(frame, encoding)))
        return E_OUTOFMEMORY;

    if (type->kind == FRAME_LIST)
        hr = add_list(file, name, value);
    else if (type->kind == FRAME_GENRE)
        hr = add_genre(file, name, value);
    else if (type->kind == FRAME_TRACK)
        hr = add_track(file, value);
    else if (type->kind == FRAME_LANGUAGE)
        hr = add_language(file, name, value);
    else
        hr = add_string(file, name, value);
    free(value);
    return hr;
}

static HRESULT add_frame(struct asf_file *file, const char *id, struct frame_data *frame, BOOL short_ids)
{
    const struct frame_type *type = NULL;
    const WCHAR *name;
    WCHAR id_name[9];
    unsigned int i;

    for (i = 0; !type && i < ARRAY_SIZE(frame_types); ++i)
        if (!strcmp(id, short_ids ? frame_types[i].short_id : frame_types[i].id))
            type = &frame_types[i];
    if (!type)
    {
        TRACE("Skipping frame %s.\n", debugstr_a(id));
        return S_OK;
    }

    if (!(name = type->name))
    {
        swprintf(id_name, ARRAY_SIZE(id_name), L"ID3/%S", type->id);
        name = id_name;
    }

    switch (type->kind)
    {
        case FRAME_COMMENT:
        case FRAME_USER_TEXT:
        case FRAME_USER_URL:
            return add_two_strings(file, type, frame);
        case FRAME_PICTURE:
            return add_picture(file, frame, short_ids);
        case FRAME_RATING:
            return add_rating(file, name, frame);
        case FRAME_PRIVATE:
            return add_private(file, name, frame);
        case FRAME_BINARY:
            return asf_add_attribute(file, ASF_SOURCE_DESCRIPTION, name, WMT_TYPE_BINARY, ASF_LAYOUT_PLAIN,
                    frame->data, frame->size);
        default:
            return add_text(file, type, name, frame);
    }
}

/* Removes the null bytes that keep a decoder from finding a frame inside of the tag */
static DWORD remove_unsynchronisation(BYTE *data, DWORD size)
{
    DWORD from, to = 0;

    for (from = 0; from < size; ++from)
    {
        data[to++] = data[from];
        if (data[from] == 0xff && from + 1 < size && !data[from + 1])
            ++from;
    }
    return to;
}

static HRESULT parse_frames(struct asf_file *file, const BYTE *data, DWORD size, BOOL short_ids)
{
    const DWORD id_size = short_ids ? 3 : 4, header_size = short_ids ? 6 : 10;
    HRESULT hr = S_OK;

    while (SUCCEEDED(hr) && size >= header_size && data[0])
    {
        const DWORD frame_size = read_big_endian(data + id_size, id_size);
        const BYTE flags = short_ids ? 0 : data[9];
        struct frame_data frame;
        char id[5] = {0};

        memcpy(id, data, id_size);
        data += header_size;
        size -= header_size;
        if (frame_size > size)
        {
            WARN("Frame %s of %lu bytes exceeds the tag.\n", debugstr_a(id), frame_size);
            break;
        }

        frame.data = data;
        frame.size = frame_size;
        data += frame_size;
        size -= frame_size;

        /* Native does not read these either */
        if (flags & FRAME_FLAGS_FORMAT)
            WARN("Skipping frame %s with flags %#x.\n", debugstr_a(id), flags);
        else if (frame.size)
            hr = add_frame(file, id, &frame, short_ids);
    }
    return hr;
}

static HRESULT read_version_2(struct asf_file *file, asf_read_callback read, void *context, UINT64 file_size)
{
    BYTE header[ID3_HEADER_SIZE], *data;
    DWORD size, start = 0;
    HRESULT hr;

    if (file_size < sizeof(header) || FAILED(read(context, 0, header, sizeof(header))))
        return S_OK;
    if (memcmp(header, "ID3", 3) || ((header[6] | header[7] | header[8] | header[9]) & 0x80))
        return S_OK;
    if (header[3] != 2 && header[3] != 3)
    {
        TRACE("Ignoring a tag of version 2.%u.\n", header[3]);
        return S_OK;
    }

    size = (header[6] << 21) | (header[7] << 14) | (header[8] << 7) | header[9];
    if (!size || size > ID3_MAX_SIZE || size > file_size - sizeof(header))
    {
        WARN("Ignoring a tag of %lu bytes.\n", size);
        return S_OK;
    }

    if (!(data = malloc(size)))
        return E_OUTOFMEMORY;
    if (FAILED(read(context, sizeof(header), data, size)))
    {
        free(data);
        return S_OK;
    }

    if (header[5] & ID3_FLAG_UNSYNC)
        size = remove_unsynchronisation(data, size);
    if (header[3] == 3 && (header[5] & ID3_FLAG_EXTENDED) && size >= 4)
    {
        const DWORD extended_size = read_big_endian(data, 4);

        start = extended_size <= size - 4 ? extended_size + 4 : size;
    }

    hr = parse_frames(file, data + start, size - start, header[3] == 2);
    free(data);
    return hr;
}

static HRESULT add_fixed_string(struct asf_file *file, const WCHAR *name, const BYTE *data, DWORD size)
{
    struct frame_data frame;
    WCHAR *value;
    HRESULT hr;

    if (asf_find_attribute(file, name))
        return S_OK;
    while (size && data[size - 1] == ' ')
        --size;
    if (!size || !data[0])
        return S_OK;

    frame.data = data;
    frame.size = size;
    if (!(value = take_string(&frame, 0)))
        return E_OUTOFMEMORY;
    hr = add_string(file, name, value);
    free(value);
    return hr;
}

static HRESULT read_version_1(struct asf_file *file, asf_read_callback read, void *context, UINT64 file_size)
{
    static const struct
    {
        const WCHAR *name;
        BYTE offset;
        BYTE size;
    }
    fields[] =
    {
        {L"Title",         3,  30},
        {L"Author",        33, 30},
        {L"WM/AlbumTitle", 63, 30},
        {L"WM/Year",       93, 4},
        {L"Description",   97, 30},
    };
    BYTE tag[ID3V1_SIZE];
    unsigned int i;
    WCHAR track[4];
    HRESULT hr;

    if (file_size < sizeof(tag) || FAILED(read(context, file_size - sizeof(tag), tag, sizeof(tag))))
        return S_OK;
    if (memcmp(tag, "TAG", 3))
        return S_OK;

    for (i = 0; i < ARRAY_SIZE(fields); ++i)
        if (FAILED(hr = add_fixed_string(file, fields[i].name, tag + fields[i].offset, fields[i].size)))
            return hr;

    /* The end of the comment can hold the track */
    if (!tag[125] && tag[126] && !asf_find_attribute(file, L"WM/Track"))
    {
        swprintf(track, ARRAY_SIZE(track), L"%u", tag[126]);
        if (FAILED(hr = add_track(file, track)))
            return hr;
    }
    if (tag[127] < ARRAY_SIZE(genres) && !asf_find_attribute(file, L"WM/Genre"))
        return add_string(file, L"WM/Genre", genres[tag[127]]);
    return S_OK;
}

HRESULT id3_read_tags(struct asf_file *file, asf_read_callback read, void *context, UINT64 file_size)
{
    HRESULT hr;

    if (FAILED(hr = read_version_2(file, read, context, file_size)))
        return hr;
    if (FAILED(hr = read_version_1(file, read, context, file_size)))
        return hr;
    asf_finish_attributes(file);
    return S_OK;
}
