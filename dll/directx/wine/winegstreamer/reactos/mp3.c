/*
 * PROJECT:     LiberNT Windows Media reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MPEG audio layer 3 files for the Windows Media reader
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#include "gst_private.h"
#include "mp3.h"
#include "nserror.h"
#include <mpg123.h>

WINE_DEFAULT_DEBUG_CHANNEL(wmvcore);

#define MP3_READ_SIZE       32768
#define MP3_FRAME_MAX_SIZE  2881
#define MP3_SAMPLE_TIME     500000 /* Native returns about 50 ms of audio at a time */

struct mp3_file
{
    asf_read_callback read;
    void *context;
    UINT64 file_size;
    UINT64 position;

    UINT64 cache_offset;
    UINT32 cache_size;

    mpg123_handle *handle;
    long rate;
    UINT32 channels;
    UINT32 frame_samples;

    BOOL compressed;
    BOOL frame_consumed;
    UINT32 output_rate;
    UINT32 output_frame_size;
    UINT64 output_position;

    BYTE *data;
    DWORD data_capacity;

    BYTE cache[MP3_READ_SIZE];
};

static INIT_ONCE mpg123_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK init_mpg123(INIT_ONCE *once, void *param, void **context)
{
    return mpg123_init() == MPG123_OK;
}

static ssize_t mp3_read_callback(void *context, void *buffer, size_t size)
{
    struct mp3_file *mp3 = context;
    size_t done = 0;

    while (done < size && mp3->position < mp3->file_size)
    {
        UINT32 offset, count;

        if (mp3->position < mp3->cache_offset || mp3->position >= mp3->cache_offset + mp3->cache_size)
        {
            count = (UINT32)min(mp3->file_size - mp3->position, MP3_READ_SIZE);
            mp3->cache_size = 0;
            if (FAILED(mp3->read(mp3->context, mp3->position, mp3->cache, count)))
                return -1;
            mp3->cache_offset = mp3->position;
            mp3->cache_size = count;
        }

        offset = (UINT32)(mp3->position - mp3->cache_offset);
        count = (UINT32)min(size - done, mp3->cache_size - offset);
        memcpy((BYTE *)buffer + done, mp3->cache + offset, count);
        mp3->position += count;
        done += count;
    }
    return (ssize_t)done;
}

static off_t mp3_seek_callback(void *context, off_t offset, int whence)
{
    struct mp3_file *mp3 = context;
    INT64 position = offset;

    if (whence == SEEK_CUR)
        position += mp3->position;
    else if (whence == SEEK_END)
        position += mp3->file_size;
    if (position < 0 || (UINT64)position > mp3->file_size)
        return -1;
    mp3->position = position;
    return (off_t)position;
}

static HRESULT mp3_open_handle(struct mp3_file *mp3, const struct wg_format *output)
{
    int encoding = MPG123_ENC_SIGNED_16, channels, err;
    long rate;

    if (mp3->handle)
        mpg123_delete(mp3->handle);
    mp3->position = 0;
    if (!(mp3->handle = mpg123_new(NULL, &err)))
        return E_OUTOFMEMORY;

    /* The media type is fixed once the file is open, so stop where the stream turns into another one. */
    mpg123_param(mp3->handle, MPG123_ADD_FLAGS, MPG123_QUIET | MPG123_SKIP_ID3V2 | MPG123_NO_FRANKENSTEIN, 0);

    if (output)
    {
        switch (output->u.audio.format)
        {
            case WG_AUDIO_FORMAT_U8:    encoding = MPG123_ENC_UNSIGNED_8; break;
            case WG_AUDIO_FORMAT_S16LE: encoding = MPG123_ENC_SIGNED_16; break;
            case WG_AUDIO_FORMAT_S24LE: encoding = MPG123_ENC_SIGNED_24; break;
            case WG_AUDIO_FORMAT_S32LE: encoding = MPG123_ENC_SIGNED_32; break;
            case WG_AUDIO_FORMAT_F32LE: encoding = MPG123_ENC_FLOAT_32; break;
            case WG_AUDIO_FORMAT_F64LE: encoding = MPG123_ENC_FLOAT_64; break;
            default:
                return NS_E_AUDIO_CODEC_NOT_INSTALLED;
        }

        if (output->u.audio.rate != mp3->rate)
            mpg123_param(mp3->handle, MPG123_FORCE_RATE, output->u.audio.rate, 0);
        if (output->u.audio.channels == 1 && mp3->channels != 1)
            mpg123_param(mp3->handle, MPG123_ADD_FLAGS, MPG123_MONO_MIX, 0);
        mpg123_format_none(mp3->handle);
        if (mpg123_format(mp3->handle, output->u.audio.rate,
                output->u.audio.channels == 1 ? MPG123_MONO : MPG123_STEREO, encoding) != MPG123_OK)
        {
            WARN("Cannot decode to %u Hz, %u channels, encoding %#x.\n",
                    output->u.audio.rate, output->u.audio.channels, encoding);
            return NS_E_AUDIO_CODEC_NOT_INSTALLED;
        }
    }

    if (mpg123_replace_reader_handle(mp3->handle, mp3_read_callback, mp3_seek_callback, NULL) != MPG123_OK
            || mpg123_open_handle(mp3->handle, mp3) != MPG123_OK
            || mpg123_getformat(mp3->handle, &rate, &channels, &encoding) != MPG123_OK)
    {
        WARN("No MPEG audio found, %s.\n", debugstr_a(mpg123_strerror(mp3->handle)));
        return NS_E_UNRECOGNIZED_STREAM_TYPE;
    }

    if (output && (rate != output->u.audio.rate || channels != output->u.audio.channels))
        return NS_E_AUDIO_CODEC_NOT_INSTALLED;

    mp3->output_rate = rate;
    mp3->output_frame_size = channels * mpg123_encsize(encoding);
    mp3->output_position = 0;
    mp3->frame_consumed = FALSE;
    return S_OK;
}

/* Frames can be found inside files of other types, whose streams must not be mistaken for the file. */
static BOOL is_other_container(const BYTE *data)
{
    static const BYTE ebml[] = {0x1a, 0x45, 0xdf, 0xa3}, mpeg_pack[] = {0, 0, 1, 0xba};

    return !memcmp(data, "RIFF", 4) || !memcmp(data, "OggS", 4) || !memcmp(data, "fLaC", 4)
            || !memcmp(data, "FLV\1", 4) || !memcmp(data, "MThd", 4) || !memcmp(data + 4, "ftyp", 4)
            || !memcmp(data, ebml, 4) || !memcmp(data, mpeg_pack, 4);
}

static HRESULT describe_stream(struct mp3_file *mp3, struct asf_file *file, UINT32 bitrate, UINT64 duration)
{
    struct asf_stream_props *stream;
    MPEGLAYER3WAVEFORMAT *format;

    memset(file, 0, sizeof(*file));
    if (!(stream = calloc(1, sizeof(*stream))))
        return E_OUTOFMEMORY;
    if (!(format = calloc(1, sizeof(*format))))
    {
        free(stream);
        return E_OUTOFMEMORY;
    }

    format->wfx.wFormatTag = WAVE_FORMAT_MPEGLAYER3;
    format->wfx.nChannels = mp3->channels;
    format->wfx.nSamplesPerSec = mp3->rate;
    format->wfx.nAvgBytesPerSec = bitrate / 8;
    format->wfx.nBlockAlign = 1;
    format->wfx.cbSize = MPEGLAYER3_WFX_EXTRA_BYTES;
    format->wID = MPEGLAYER3_ID_MPEG;
    format->nFramesPerBlock = 1;

    stream->number = 1;
    stream->kind = ASF_STREAM_AUDIO;
    stream->type_data = (BYTE *)format;
    stream->type_data_size = sizeof(*format);
    stream->data_bitrate = bitrate;

    file->file_size = mp3->file_size;
    file->flags = ASF_FILE_FLAG_SEEKABLE;
    file->play_duration = file->send_duration = duration;
    file->max_bitrate = bitrate;
    file->streams = stream;
    file->stream_count = 1;
    return S_OK;
}

HRESULT mp3_open(struct mp3_file **out, struct asf_file *file, asf_read_callback read,
        void *context, UINT64 file_size)
{
    struct mpg123_frameinfo info;
    struct mp3_file *mp3;
    UINT64 duration;
    BYTE magic[8];
    off_t length;
    HRESULT hr;

    *out = NULL;

    if (!file_size)
        return NS_E_INVALID_DATA;
    /* TODO: files whose size does not fit in the offsets of the decoder library */
    if (file_size < sizeof(magic) || file_size > LONG_MAX)
        return NS_E_UNRECOGNIZED_STREAM_TYPE;
    if (!InitOnceExecuteOnce(&mpg123_once, init_mpg123, NULL, NULL))
        return E_OUTOFMEMORY;

    if (!(mp3 = calloc(1, sizeof(*mp3))))
        return E_OUTOFMEMORY;
    mp3->read = read;
    mp3->context = context;
    mp3->file_size = file_size;

    if (mp3_read_callback(mp3, magic, sizeof(magic)) != sizeof(magic))
        hr = E_FAIL;
    else if (is_other_container(magic))
        hr = NS_E_UNRECOGNIZED_STREAM_TYPE;
    else
        hr = mp3_open_handle(mp3, NULL);

    if (SUCCEEDED(hr) && (mpg123_info(mp3->handle, &info) != MPG123_OK || info.layer != 3))
        hr = NS_E_UNRECOGNIZED_STREAM_TYPE;
    if (FAILED(hr))
    {
        mp3_close(mp3);
        return hr;
    }

    mp3->rate = info.rate;
    mp3->channels = info.mode == MPG123_M_MONO ? 1 : 2;
    mp3->frame_samples = info.version == MPG123_1_0 ? 1152 : 576;

    length = mpg123_length(mp3->handle);
    duration = length > 0 ? (UINT64)length * 10000000 / mp3->rate : 0;
    if (duration)
        info.bitrate = (int)min(file_size * 8 * 10000 / duration, 320);

    TRACE("%lu Hz, %u channels, %d kbps, duration %I64u.\n", mp3->rate, mp3->channels, info.bitrate, duration);

    if (FAILED(hr = describe_stream(mp3, file, info.bitrate * 1000, duration)))
    {
        mp3_close(mp3);
        return hr;
    }
    if (FAILED(hr = id3_read_tags(file, read, context, file_size)))
    {
        asf_free_file(file);
        mp3_close(mp3);
        return hr;
    }

    *out = mp3;
    return S_OK;
}

void mp3_close(struct mp3_file *mp3)
{
    if (!mp3)
        return;
    if (mp3->handle)
        mpg123_delete(mp3->handle);
    free(mp3->data);
    free(mp3);
}

HRESULT mp3_set_output(struct mp3_file *mp3, const struct wg_format *output)
{
    mp3->compressed = !output;
    return mp3_open_handle(mp3, output);
}

HRESULT mp3_seek(struct mp3_file *mp3, UINT64 time)
{
    UINT64 target;
    off_t position;

    if (mp3->compressed)
    {
        target = time * mp3->rate / 10000000 / mp3->frame_samples;
        position = mpg123_seek_frame(mp3->handle, (off_t)min(target, LONG_MAX), SEEK_SET);
        mp3->frame_consumed = FALSE;
    }
    else
    {
        target = time * mp3->output_rate / 10000000;
        position = mpg123_seek(mp3->handle, (off_t)min(target, LONG_MAX), SEEK_SET);
    }

    if (position < 0)
    {
        WARN("Failed to seek to %I64u, %s.\n", time, debugstr_a(mpg123_strerror(mp3->handle)));
        return E_FAIL;
    }
    mp3->output_position = position;
    return S_OK;
}

static HRESULT append_data(struct mp3_file *mp3, DWORD *size, const void *data, DWORD count)
{
    if (count > mp3->data_capacity - *size)
    {
        DWORD capacity = max(mp3->data_capacity * 2, *size + count);
        BYTE *new_data;

        if (!(new_data = realloc(mp3->data, capacity)))
            return E_OUTOFMEMORY;
        mp3->data = new_data;
        mp3->data_capacity = capacity;
    }
    memcpy(mp3->data + *size, data, count);
    *size += count;
    return S_OK;
}

static HRESULT read_compressed(struct mp3_file *mp3, DWORD *size, UINT64 *pts, UINT64 *duration)
{
    unsigned long header;
    unsigned char *body;
    size_t body_size;
    BYTE bytes[4];
    HRESULT hr;
    int err;

    /* A frame which was already read, for its format or by seeking, is still waiting. */
    if (mp3->frame_consumed || mpg123_framedata(mp3->handle, &header, &body, &body_size) != MPG123_OK)
    {
        do
            err = mpg123_framebyframe_next(mp3->handle);
        while (err == MPG123_NEW_FORMAT);
        if (err != MPG123_OK || mpg123_framedata(mp3->handle, &header, &body, &body_size) != MPG123_OK)
            return S_FALSE;
    }
    mp3->frame_consumed = TRUE;

    bytes[0] = (BYTE)(header >> 24);
    bytes[1] = (BYTE)(header >> 16);
    bytes[2] = (BYTE)(header >> 8);
    bytes[3] = (BYTE)header;
    if (FAILED(hr = append_data(mp3, size, bytes, sizeof(bytes)))
            || FAILED(hr = append_data(mp3, size, body, (DWORD)body_size)))
        return hr;

    *pts = (UINT64)mpg123_tellframe(mp3->handle) * mp3->frame_samples * 10000000 / mp3->rate;
    *duration = (UINT64)mp3->frame_samples * 10000000 / mp3->rate;
    return S_OK;
}

static HRESULT read_decoded(struct mp3_file *mp3, DWORD *size, UINT64 *pts, UINT64 *duration)
{
    const DWORD wanted = (DWORD)((UINT64)mp3->output_rate * MP3_SAMPLE_TIME / 10000000) * mp3->output_frame_size;
    UINT64 end;
    HRESULT hr;

    while (*size < wanted)
    {
        unsigned char *audio;
        size_t bytes;
        off_t frame = 0;
        int err;

        if ((err = mpg123_decode_frame(mp3->handle, &frame, &audio, &bytes)) == MPG123_NEW_FORMAT)
            continue;
        if (err != MPG123_OK)
        {
            if (err != MPG123_DONE)
                WARN("Stopping at frame %ld, %s.\n", (long)frame, debugstr_a(mpg123_strerror(mp3->handle)));
            break;
        }
        if (bytes && FAILED(hr = append_data(mp3, size, audio, (DWORD)bytes)))
            return hr;
    }
    if (!*size)
        return S_FALSE;

    end = mp3->output_position + *size / mp3->output_frame_size;
    *pts = mp3->output_position * 10000000 / mp3->output_rate;
    *duration = end * 10000000 / mp3->output_rate - *pts;
    mp3->output_position = end;
    return S_OK;
}

HRESULT mp3_read(struct mp3_file *mp3, const BYTE **data, DWORD *size, UINT64 *pts, UINT64 *duration)
{
    HRESULT hr;

    *size = 0;
    if (mp3->compressed)
        hr = read_compressed(mp3, size, pts, duration);
    else
        hr = read_decoded(mp3, size, pts, duration);
    *data = mp3->data;
    return hr;
}
