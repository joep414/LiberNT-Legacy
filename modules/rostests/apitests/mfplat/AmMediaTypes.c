/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the conversion of media types between DirectShow and Media Foundation for unknown formats
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <dshow.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>

static const GUID NoFormat;

static void CheckType(IMFMediaType *type, const AM_MEDIA_TYPE *am_type, UINT32 count, BOOL format, UINT32 blob_size)
{
    UINT32 value;
    HRESULT hr;
    GUID guid;

    hr = IMFMediaType_GetCount(type, &value);
    ok(hr == S_OK && value == count, "Unexpected hr 0x%lx, count %u, expected %u.\n", hr, value, count);
    hr = IMFMediaType_GetGUID(type, &MF_MT_MAJOR_TYPE, &guid);
    ok(hr == S_OK && IsEqualGUID(&guid, &am_type->majortype), "Unexpected hr 0x%lx, major %s.\n", hr, wine_dbgstr_guid(&guid));
    hr = IMFMediaType_GetGUID(type, &MF_MT_SUBTYPE, &guid);
    ok(hr == S_OK && IsEqualGUID(&guid, &am_type->subtype), "Unexpected hr 0x%lx, subtype %s.\n", hr, wine_dbgstr_guid(&guid));
    hr = IMFMediaType_GetGUID(type, &MF_MT_AM_FORMAT_TYPE, &guid);
    ok(hr == (format ? S_OK : MF_E_ATTRIBUTENOTFOUND), "Unexpected hr 0x%lx.\n", hr);
    if (hr == S_OK)
        ok(IsEqualGUID(&guid, &am_type->formattype), "Unexpected format %s.\n", wine_dbgstr_guid(&guid));
    hr = IMFMediaType_GetBlobSize(type, &MF_MT_USER_DATA, &value);
    ok(hr == (blob_size != ~0u ? S_OK : MF_E_ATTRIBUTENOTFOUND), "Unexpected hr 0x%lx.\n", hr);
    if (hr == S_OK)
        ok(value == blob_size, "Unexpected blob size %u, expected %u.\n", value, blob_size);
    value = 0;
    IMFMediaType_GetUINT32(type, &MF_MT_ALL_SAMPLES_INDEPENDENT, &value);
    ok(value == !am_type->bTemporalCompression, "Unexpected independent %u.\n", value);
    value = 0;
    IMFMediaType_GetUINT32(type, &MF_MT_FIXED_SIZE_SAMPLES, &value);
    ok(value == am_type->bFixedSizeSamples, "Unexpected fixed size %u.\n", value);
    value = 0;
    IMFMediaType_GetUINT32(type, &MF_MT_SAMPLE_SIZE, &value);
    ok(value == am_type->lSampleSize, "Unexpected sample size %u.\n", value);
}

static void TestUnknownFormats(void)
{
    static const GUID format = {0xf4bf7d73, 0xd7fb, 0x428c, {0x83, 0xc1, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06}};
    static const GUID subtype = {0x2c96e574, 0x6141, 0x43b3, {0x8c, 0x2f, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06}};
    static const struct
    {
        const GUID *major, *format;
        ULONG size;
        BOOL fixed, temporal;
        ULONG sample_size;
        HRESULT init_hr;
        UINT32 init_count;
        HRESULT create_hr;
        UINT32 create_count;
        BOOL create_format;
        UINT32 create_blob;
    }
    tests[] =
    {
        { &MEDIATYPE_Audio, &format, 0, FALSE, FALSE, 0, S_OK, 4, S_OK, 7, TRUE, 0 },
        { &MEDIATYPE_Audio, &format, 20, TRUE, FALSE, 8, S_OK, 7, S_OK, 7, TRUE, 20 },
        { &MEDIATYPE_Audio, &format, 20, FALSE, TRUE, 0, S_OK, 4, S_OK, 7, TRUE, 20 },
        { &MEDIATYPE_Audio, &FORMAT_None, 0, FALSE, FALSE, 0, S_OK, 4, S_OK, 3, FALSE, ~0u },
        { &MEDIATYPE_Audio, &NoFormat, 0, FALSE, TRUE, 0, S_OK, 3, S_OK, 2, FALSE, ~0u },
        { &MEDIATYPE_Audio, &NoFormat, 20, TRUE, FALSE, 8, S_OK, 7, S_OK, 5, FALSE, ~0u },
        { &MEDIATYPE_Audio, &FORMAT_WaveFormatEx, 10, FALSE, FALSE, 0, E_INVALIDARG, 0, E_INVALIDARG },
        { &MEDIATYPE_Audio, &FORMAT_WaveFormatEx, 0, FALSE, FALSE, 0, E_POINTER, 0, S_OK, 3, FALSE, ~0u },
        { &MEDIATYPE_Video, &format, 0, FALSE, FALSE, 0, S_OK, 4, E_INVALIDARG },
        { &MEDIATYPE_Video, &format, 20, TRUE, FALSE, 8, S_OK, 7, E_INVALIDARG },
        { &MEDIATYPE_Video, &FORMAT_None, 0, FALSE, FALSE, 0, S_OK, 4, S_OK, 3, FALSE, ~0u },
        { &MEDIATYPE_Video, &NoFormat, 20, TRUE, FALSE, 8, S_OK, 7, S_OK, 5, FALSE, ~0u },
        { &MEDIATYPE_Video, &FORMAT_VideoInfo, 10, FALSE, FALSE, 0, E_INVALIDARG, 0, E_INVALIDARG },
        { &MEDIATYPE_Stream, &format, 20, TRUE, FALSE, 8, S_OK, 7, S_OK, 7, TRUE, 20 },
        { &MEDIATYPE_Stream, &NoFormat, 0, FALSE, FALSE, 0, S_OK, 4, S_OK, 4, TRUE, ~0u },
        { &MEDIATYPE_Stream, &NoFormat, 20, TRUE, TRUE, 8, S_OK, 6, S_OK, 6, TRUE, 20 },
        { &MEDIATYPE_Stream, &FORMAT_None, 0, FALSE, FALSE, 0, S_OK, 4, S_OK, 4, TRUE, ~0u },
    };
    BYTE block[20] = {0};
    IMFMediaType *type;
    AM_MEDIA_TYPE mt;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(tests); ++i)
    {
        winetest_push_context("test %u", i);
        memset(&mt, 0, sizeof(mt));
        mt.majortype = *tests[i].major;
        mt.subtype = subtype;
        mt.formattype = *tests[i].format;
        mt.cbFormat = tests[i].size;
        mt.pbFormat = tests[i].size ? block : NULL;
        mt.bFixedSizeSamples = tests[i].fixed;
        mt.bTemporalCompression = tests[i].temporal;
        mt.lSampleSize = tests[i].sample_size;

        winetest_push_context("init");
        MFCreateMediaType(&type);
        hr = MFInitMediaTypeFromAMMediaType(type, &mt);
        ok(hr == tests[i].init_hr, "Unexpected hr 0x%lx.\n", hr);
        if (hr == S_OK)
            CheckType(type, &mt, tests[i].init_count, TRUE, tests[i].size ? tests[i].size : ~0u);
        IMFMediaType_Release(type);
        winetest_pop_context();

        winetest_push_context("create");
        type = NULL;
        hr = MFCreateMediaTypeFromRepresentation(AM_MEDIA_TYPE_REPRESENTATION, &mt, &type);
        ok(hr == tests[i].create_hr, "Unexpected hr 0x%lx.\n", hr);
        if (hr == S_OK)
        {
            CheckType(type, &mt, tests[i].create_count, tests[i].create_format, tests[i].create_blob);
            IMFMediaType_Release(type);
        }
        winetest_pop_context();
        winetest_pop_context();
    }
}

/* The other direction: what becomes of a type with a format identifier and a block of its own. */
static void TestToAmMediaType(void)
{
    static const GUID format = {0xf4bf7d73, 0xd7fb, 0x428c, {0x83, 0xc1, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06}};
    static const GUID other = {0x7a0c51f3, 0x18de, 0x4c0b, {0x9e, 0x44, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06}};
    static const GUID subtype = {0x2c96e574, 0x6141, 0x43b3, {0x8c, 0x2f, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06}};
    static const BYTE block[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    static const struct
    {
        const GUID *major, *subtype, *requested;
        /* The attributes of the type. */
        BOOL format, block;
        INT independent;
        HRESULT hr;
        const GUID *format_type;
        ULONG size;
        BOOL temporal;
    }
    tests[] =
    {
        { &MFMediaType_Audio, &subtype, &NoFormat, TRUE, TRUE, 1, S_OK, &format, sizeof(block), FALSE },
        { &MFMediaType_Audio, &subtype, &NoFormat, TRUE, TRUE, 0, S_OK, &format, sizeof(block), TRUE },
        { &MFMediaType_Audio, &subtype, &NoFormat, TRUE, TRUE, -1, S_OK, &format, sizeof(block), FALSE },
        { &MFMediaType_Audio, &subtype, &NoFormat, TRUE, FALSE, 1, MF_E_ATTRIBUTENOTFOUND },
        { &MFMediaType_Audio, &subtype, &NoFormat, FALSE, TRUE, 1, S_OK, &NoFormat, 0, FALSE },
        { &MFMediaType_Audio, &subtype, &NoFormat, FALSE, FALSE, 0, S_OK, &NoFormat, 0, TRUE },
        { &MFMediaType_Audio, &subtype, &other, TRUE, TRUE, 1, S_OK, &format, sizeof(block), FALSE },
        { &MFMediaType_Audio, &subtype, &FORMAT_VideoInfo, TRUE, TRUE, 1, E_INVALIDARG },
        /* A wave format carries the block behind its header. */
        { &MFMediaType_Audio, &MFAudioFormat_PCM, &NoFormat, TRUE, TRUE, 1, S_OK, &FORMAT_WaveFormatEx,
          sizeof(WAVEFORMATEX) + sizeof(block), FALSE },
        { &MFMediaType_Audio, &MFAudioFormat_PCM, &other, TRUE, TRUE, 1, S_OK, &format, sizeof(block), FALSE },
        { &MFMediaType_Video, &subtype, &other, TRUE, TRUE, 1, S_OK, &format, sizeof(block), FALSE },
        { &MFMediaType_Video, &subtype, &other, TRUE, FALSE, 1, MF_E_ATTRIBUTENOTFOUND },
        { &MFMediaType_Video, &subtype, &FORMAT_WaveFormatEx, TRUE, TRUE, 1, E_INVALIDARG },
        { &MFMediaType_Stream, &subtype, &NoFormat, TRUE, TRUE, 1, S_OK, &format, sizeof(block), FALSE },
        { &MFMediaType_Stream, &subtype, &NoFormat, TRUE, TRUE, 0, S_OK, &format, sizeof(block), TRUE },
        { &MFMediaType_Stream, &subtype, &NoFormat, TRUE, FALSE, 1, MF_E_ATTRIBUTENOTFOUND },
        { &MFMediaType_Stream, &subtype, &NoFormat, FALSE, TRUE, 1, S_OK, &NoFormat, 0, FALSE },
        { &MFMediaType_Stream, &subtype, &FORMAT_WaveFormatEx, TRUE, TRUE, 1, E_INVALIDARG },
        { &MFMediaType_Stream, &subtype, &FORMAT_VideoInfo, TRUE, TRUE, 1, E_INVALIDARG },
    };
    AM_MEDIA_TYPE mt, *ptr;
    IMFMediaType *type;
    HRESULT hr;
    UINT i, j;

    for (i = 0; i < ARRAY_SIZE(tests); i++)
    {
        MFCreateMediaType(&type);
        IMFMediaType_SetGUID(type, &MF_MT_MAJOR_TYPE, tests[i].major);
        IMFMediaType_SetGUID(type, &MF_MT_SUBTYPE, tests[i].subtype);
        IMFMediaType_SetUINT32(type, &MF_MT_FIXED_SIZE_SAMPLES, TRUE);
        IMFMediaType_SetUINT32(type, &MF_MT_SAMPLE_SIZE, 0x1010);
        if (tests[i].format)
            IMFMediaType_SetGUID(type, &MF_MT_AM_FORMAT_TYPE, &format);
        if (tests[i].block)
            IMFMediaType_SetBlob(type, &MF_MT_USER_DATA, block, sizeof(block));
        if (tests[i].independent >= 0)
            IMFMediaType_SetUINT32(type, &MF_MT_ALL_SAMPLES_INDEPENDENT, tests[i].independent);

        /* The representation is the same as asking for no format. */
        for (j = 0; j < (IsEqualGUID(tests[i].requested, &NoFormat) ? 2 : 1); j++)
        {
            winetest_push_context("to am %u/%u", i, j);
            memset(&mt, 0xcc, sizeof(mt));
            ptr = NULL;
            if (!j)
                hr = MFInitAMMediaTypeFromMFMediaType(type, *tests[i].requested, &mt);
            else if (SUCCEEDED(hr = IMFMediaType_GetRepresentation(type, AM_MEDIA_TYPE_REPRESENTATION, (void **)&ptr)))
                mt = *ptr;
            ok(hr == tests[i].hr, "Unexpected hr 0x%lx.\n", hr);
            if (hr == S_OK && tests[i].hr == S_OK)
            {
                ok(IsEqualGUID(&mt.majortype, tests[i].major), "Unexpected major %s.\n", wine_dbgstr_guid(&mt.majortype));
                ok(IsEqualGUID(&mt.subtype, tests[i].subtype), "Unexpected subtype %s.\n", wine_dbgstr_guid(&mt.subtype));
                ok(IsEqualGUID(&mt.formattype, tests[i].format_type), "Unexpected format %s.\n", wine_dbgstr_guid(&mt.formattype));
                ok(mt.bFixedSizeSamples == TRUE, "Unexpected fixed size %d.\n", mt.bFixedSizeSamples);
                ok(mt.bTemporalCompression == tests[i].temporal, "Unexpected temporal %d.\n", mt.bTemporalCompression);
                ok(mt.lSampleSize == 0x1010, "Unexpected sample size %lu.\n", mt.lSampleSize);
                ok(mt.cbFormat == tests[i].size, "Unexpected size %lu.\n", mt.cbFormat);
                ok(!mt.pbFormat == !tests[i].size, "Unexpected block %p.\n", mt.pbFormat);
                if (mt.cbFormat == tests[i].size && mt.cbFormat >= sizeof(block))
                    ok(!memcmp(mt.pbFormat + mt.cbFormat - sizeof(block), block, sizeof(block)), "Unexpected block.\n");
            }
            if (ptr)
                IMFMediaType_FreeRepresentation(type, AM_MEDIA_TYPE_REPRESENTATION, ptr);
            else if (hr == S_OK)
                CoTaskMemFree(mt.pbFormat);
            winetest_pop_context();
        }

        hr = IMFMediaType_GetRepresentation(type, FORMAT_WaveFormatEx, (void **)&ptr);
        ok(hr == MF_E_UNSUPPORTED_REPRESENTATION, "Unexpected hr 0x%lx.\n", hr);
        IMFMediaType_Release(type);
    }
}

START_TEST(AmMediaTypes)
{
    ok(MFStartup(MF_VERSION, MFSTARTUP_LITE) == S_OK, "MFStartup failed\n");
    TestUnknownFormats();
    TestToAmMediaType();
    MFShutdown();
}
