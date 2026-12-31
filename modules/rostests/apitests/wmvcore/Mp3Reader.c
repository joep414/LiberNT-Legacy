/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Test for reading MP3 files, and for the state of the asynchronous reader
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <float.h>
#include <wingdi.h>
#include <mmreg.h>
#include <objbase.h>
#include <strmif.h>
#include <uuids.h>
#include <wmsdk.h>
#include <asferr.h>
#include <nserror.h>

#define SECOND 10000000ULL
#define DURATION 13760000ULL

static WCHAR g_Path[MAX_PATH];
static HANDLE g_Event;
static CRITICAL_SECTION g_Lock;
static WMT_STATUS g_Status[32];
static HRESULT g_StatusHr[32];
static PVOID g_StatusContext[32];
static ULONG g_StatusCount;
static LONG g_Samples;
static QWORD g_FirstTime, g_LastTime;
static DWORD g_FirstTick;
static IWMReaderCallbackAdvanced *g_Advanced;

static HRESULT WINAPI Callback_QueryInterface(IWMReaderCallback *This, REFIID Iid, void **Out)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IWMStatusCallback) ||
        IsEqualIID(Iid, &IID_IWMReaderCallback))
    {
        *Out = This;
        return S_OK;
    }
    if (g_Advanced && IsEqualIID(Iid, &IID_IWMReaderCallbackAdvanced))
    {
        *Out = g_Advanced;
        return S_OK;
    }
    *Out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Callback_AddRef(IWMReaderCallback *This)
{
    return 2;
}

static ULONG WINAPI Callback_Release(IWMReaderCallback *This)
{
    return 1;
}

static HRESULT WINAPI Callback_OnStatus(IWMReaderCallback *This, WMT_STATUS Status, HRESULT hr,
                                        WMT_ATTR_DATATYPE Type, BYTE *Value, void *Context)
{
    EnterCriticalSection(&g_Lock);
    if (g_StatusCount < RTL_NUMBER_OF(g_Status))
    {
        g_Status[g_StatusCount] = Status;
        g_StatusHr[g_StatusCount] = hr;
        g_StatusContext[g_StatusCount] = Context;
        ++g_StatusCount;
    }
    LeaveCriticalSection(&g_Lock);
    SetEvent(g_Event);
    return S_OK;
}

static HRESULT WINAPI Callback_OnSample(IWMReaderCallback *This, DWORD Output, QWORD Time, QWORD Duration,
                                        DWORD Flags, INSSBuffer *Sample, void *Context)
{
    if (InterlockedIncrement(&g_Samples) == 1)
    {
        g_FirstTime = Time;
        g_FirstTick = GetTickCount();
    }
    g_LastTime = Time;
    return S_OK;
}

static IWMReaderCallbackVtbl g_CallbackVtbl =
{
    Callback_QueryInterface,
    Callback_AddRef,
    Callback_Release,
    Callback_OnStatus,
    Callback_OnSample,
};
static IWMReaderCallback g_Callback = { &g_CallbackVtbl };

#define ExpectStatus(Status, hr, Context) ExpectStatus_(__LINE__, Status, hr, Context)
static void ExpectStatus_(int Line, WMT_STATUS Status, HRESULT hr, PVOID Context)
{
    DWORD Start = GetTickCount();
    BOOL Found = FALSE;

    while (!Found && GetTickCount() - Start < 10000)
    {
        EnterCriticalSection(&g_Lock);
        if (g_StatusCount)
        {
            ok_(__FILE__, Line)(g_Status[0] == Status, "Got status %d, expected %d\n", g_Status[0], Status);
            ok_(__FILE__, Line)(g_StatusHr[0] == hr, "Got hr 0x%lx, expected 0x%lx\n", g_StatusHr[0], hr);
            ok_(__FILE__, Line)(g_StatusContext[0] == Context, "Got context %p\n", g_StatusContext[0]);
            --g_StatusCount;
            MoveMemory(g_Status, g_Status + 1, g_StatusCount * sizeof(*g_Status));
            MoveMemory(g_StatusHr, g_StatusHr + 1, g_StatusCount * sizeof(*g_StatusHr));
            MoveMemory(g_StatusContext, g_StatusContext + 1, g_StatusCount * sizeof(*g_StatusContext));
            Found = TRUE;
        }
        LeaveCriticalSection(&g_Lock);
        if (!Found)
            WaitForSingleObject(g_Event, 100);
    }
    ok_(__FILE__, Line)(Found, "Status %d did not arrive\n", Status);
}

static void WaitSamples(LONG Count)
{
    DWORD Start = GetTickCount();

    while (g_Samples < Count && GetTickCount() - Start < 10000)
        Sleep(5);
    ok(g_Samples >= Count, "Only %ld samples arrived\n", g_Samples);
}

static BOOL WriteTestFile(PCWSTR Name, const void *Prefix, DWORD PrefixSize, DWORD MaxSize)
{
    HRSRC Resource = FindResourceW(NULL, MAKEINTRESOURCEW(1), (LPCWSTR)RT_RCDATA);
    DWORD Size = min(SizeofResource(NULL, Resource), MaxSize), Written;
    HANDLE File;

    GetTempPathW(RTL_NUMBER_OF(g_Path), g_Path);
    lstrcatW(g_Path, Name);
    File = CreateFileW(g_Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    if (PrefixSize)
        WriteFile(File, Prefix, PrefixSize, &Written, NULL);
    if (Size)
        WriteFile(File, LockResource(LoadResource(NULL, Resource)), Size, &Written, NULL);
    CloseHandle(File);
    return TRUE;
}

static ULONG ReadAll(IWMSyncReader *Reader, QWORD *Bytes, QWORD *Begin, QWORD *End, LONG *Peak)
{
    QWORD Time, Duration, Expected = 0;
    DWORD Flags, Output = 0x55, Size;
    INSSBuffer *Sample;
    ULONG Count = 0, i;
    WORD Stream;
    HRESULT hr;
    BYTE *Data;

    *Bytes = *Begin = *End = 0;
    *Peak = 0;
    while ((hr = IWMSyncReader_GetNextSample(Reader, 0, &Sample, &Time, &Duration, &Flags, &Output, &Stream)) == S_OK)
    {
        ok(Stream == 1, "Got stream %u\n", Stream);
        /* Native leaves the output alone for compressed samples */
        ok(Output == 0 || Output == 0x55, "Got output %lu\n", Output);
        if (!Count++)
        {
            *Begin = Time;
            ok(Flags & WM_SF_DISCONTINUITY, "Got flags 0x%lx\n", Flags);
        }
        else
        {
            /* Native rounds to milliseconds */
            ok(Time + 20000 >= Expected && Time <= Expected + 20000, "Got time %I64u, expected %I64u\n", Time, Expected);
        }
        ok(Flags & WM_SF_CLEANPOINT, "Got flags 0x%lx\n", Flags);
        Expected = *End = Time + Duration;

        INSSBuffer_GetBufferAndLength(Sample, &Data, &Size);
        *Bytes += Size;
        for (i = 0; i + 1 < Size; i += 2)
            *Peak = max(*Peak, abs(*(SHORT *)(Data + i)));
        INSSBuffer_Release(Sample);
    }
    ok(hr == NS_E_NO_MORE_SAMPLES, "Got hr 0x%lx\n", hr);
    return Count;
}

static void SetFormat(IWMSyncReader *Reader, DWORD Rate, WORD Channels, WORD Bits)
{
    BYTE Buffer[sizeof(WM_MEDIA_TYPE) + 256];
    WM_MEDIA_TYPE *Type = (WM_MEDIA_TYPE *)Buffer;
    IWMOutputMediaProps *Props;
    WAVEFORMATEX *Format;
    DWORD Size = sizeof(Buffer);
    HRESULT hr;

    hr = IWMSyncReader_GetOutputProps(Reader, 0, &Props);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMOutputMediaProps_GetMediaType(Props, Type, &Size);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    Format = (WAVEFORMATEX *)Type->pbFormat;
    Format->nSamplesPerSec = Rate;
    Format->nChannels = Channels;
    Format->wBitsPerSample = Bits;
    Format->nBlockAlign = Channels * Bits / 8;
    Format->nAvgBytesPerSec = Rate * Format->nBlockAlign;
    Type->lSampleSize = Format->nBlockAlign;
    hr = IWMOutputMediaProps_SetMediaType(Props, Type);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMSyncReader_SetOutputProps(Reader, 0, Props);
    ok(SUCCEEDED(hr), "Got hr 0x%lx for %lu Hz, %u channels, %u bits\n", hr, Rate, Channels, Bits);
    IWMOutputMediaProps_Release(Props);
    hr = IWMSyncReader_SetRange(Reader, 0, 0);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
}

static void ExpectAudio(IWMSyncReader *Reader, QWORD Start, DWORD BytesPerSecond)
{
    QWORD Bytes, Begin, End, Expected = (DURATION - Start) * BytesPerSecond / SECOND;
    LONG Peak;

    ReadAll(Reader, &Bytes, &Begin, &End, &Peak);
    ok(Begin == Start, "Started at %I64u, expected %I64u\n", Begin, Start);
    ok(End > DURATION - SECOND / 10 && End < DURATION + SECOND / 10, "Ended at %I64u\n", End);
    ok(Bytes > Expected * 9 / 10 && Bytes < Expected * 11 / 10, "Got %I64u bytes, expected about %I64u\n", Bytes, Expected);
    ok(Peak > 1000, "The audio is silent, peak %ld\n", Peak);
}

static QWORD GetAttribute(IWMHeaderInfo *Header, PCWSTR Name, WMT_ATTR_DATATYPE ExpectedType, WORD ExpectedSize)
{
    WMT_ATTR_DATATYPE Type = 0x55;
    WORD Stream = 0, Size = 0;
    QWORD Value = 0;
    HRESULT hr;

    hr = IWMHeaderInfo_GetAttributeByName(Header, &Stream, Name, &Type, NULL, &Size);
    ok(hr == S_OK, "%S: got hr 0x%lx\n", Name, hr);
    ok(Size == ExpectedSize, "%S: got size %u\n", Name, Size);
    Size = sizeof(Value);
    hr = IWMHeaderInfo_GetAttributeByName(Header, &Stream, Name, &Type, (BYTE *)&Value, &Size);
    ok(hr == S_OK, "%S: got hr 0x%lx\n", Name, hr);
    ok(Type == ExpectedType, "%S: got type %d\n", Name, Type);
    ok(Size == ExpectedSize, "%S: got size %u\n", Name, Size);
    return Value;
}

static void Test_Attributes(IWMHeaderInfo *Header)
{
    static const PCWSTR FalseNames[] =
    {
        L"Stridable", L"Broadcast", L"Is_Protected", L"Is_Trusted", L"HasImage", L"HasScript", L"HasVideo",
        L"HasAttachedImages", L"Can_Skip_Backward", L"Can_Skip_Forward", L"HasArbitraryDataStream",
        L"HasFileTransferStream",
    };
    WMT_ATTR_DATATYPE Type;
    WORD Stream = 0, Count = 0, NameLength, Size, i;
    WCHAR Name[64];
    BYTE Value[512];
    QWORD Number;
    HRESULT hr;

    Number = GetAttribute(Header, L"Duration", WMT_TYPE_QWORD, sizeof(QWORD));
    ok(Number > DURATION - SECOND / 50 && Number < DURATION + SECOND / 50, "Got duration %I64u\n", Number);
    Number = GetAttribute(Header, L"Bitrate", WMT_TYPE_DWORD, sizeof(DWORD));
    ok(Number == 56000, "Got bitrate %I64u\n", Number);
    Number = GetAttribute(Header, L"CurrentBitrate", WMT_TYPE_DWORD, sizeof(DWORD));
    ok(Number == 56000, "Got bitrate %I64u\n", Number);
    Number = GetAttribute(Header, L"FileSize", WMT_TYPE_QWORD, sizeof(QWORD));
    ok(Number == 9636, "Got size %I64u\n", Number);
    Number = GetAttribute(Header, L"WM/ContainerFormat", WMT_TYPE_DWORD, sizeof(DWORD));
    ok(Number == WMT_Storage_Format_MP3, "Got format %I64u\n", Number);
    ok(GetAttribute(Header, L"Seekable", WMT_TYPE_BOOL, sizeof(BOOL)) == TRUE, "Not seekable\n");
    ok(GetAttribute(Header, L"HasAudio", WMT_TYPE_BOOL, sizeof(BOOL)) == TRUE, "No audio\n");
    for (i = 0; i < RTL_NUMBER_OF(FalseNames); ++i)
        ok(GetAttribute(Header, FalseNames[i], WMT_TYPE_BOOL, sizeof(BOOL)) == FALSE, "%S is set\n", FalseNames[i]);

    Size = sizeof(Value);
    hr = IWMHeaderInfo_GetAttributeByName(Header, &Stream, L"Nonexistent", &Type, Value, &Size);
    ok(hr == ASF_E_NOTFOUND, "Got hr 0x%lx\n", hr);

    /* Every attribute can be enumerated */
    hr = IWMHeaderInfo_GetAttributeCount(Header, 0, &Count);
    ok(hr == S_OK && Count >= 21, "Got hr 0x%lx, %u attributes\n", hr, Count);
    hr = IWMHeaderInfo_GetAttributeCount(Header, 1, &Count);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    for (i = 0; i < Count; ++i)
    {
        NameLength = 0;
        hr = IWMHeaderInfo_GetAttributeByIndex(Header, i, &Stream, NULL, &NameLength, &Type, NULL, &Size);
        ok(hr == S_OK, "%u: got hr 0x%lx\n", i, hr);
        ok(NameLength > 1, "%u: got name length %u\n", i, NameLength);
        NameLength = RTL_NUMBER_OF(Name);
        Size = sizeof(Value);
        hr = IWMHeaderInfo_GetAttributeByIndex(Header, i, &Stream, Name, &NameLength, &Type, Value, &Size);
        ok(hr == S_OK, "%u: got hr 0x%lx\n", i, hr);
        ok(NameLength == lstrlenW(Name) + 1, "%u: got name length %u for %S\n", i, NameLength, Name);
    }
    hr = IWMHeaderInfo_GetAttributeByIndex(Header, Count, &Stream, Name, &NameLength, &Type, Value, &Size);
    ok(hr == ASF_E_NOTFOUND, "Got hr 0x%lx\n", hr);
}

static void Test_HeaderInfo(void)
{
    WCHAR Name[64], Description[64];
    WORD Count, NameLength, DescriptionLength, Size, Language, Attributes, Indices[64], i;
    WMT_CODEC_INFO_TYPE CodecType;
    WMT_ATTR_DATATYPE Type;
    IWMHeaderInfo3 *Header;
    IWMSyncReader *Reader;
    DWORD Codecs, LongSize;
    BYTE Value[512];
    QWORD Time;
    HRESULT hr;

    hr = WMCreateSyncReader(NULL, 0, &Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMSyncReader_QueryInterface(Reader, &IID_IWMHeaderInfo3, (void **)&Header);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    /* There is no file yet */
    hr = IWMHeaderInfo3_GetMarkerCount(Header, &Count);
    ok(hr == NS_E_BUSY, "Got hr 0x%lx\n", hr);
    hr = IWMHeaderInfo3_GetScriptCount(Header, &Count);
    ok(hr == NS_E_BUSY, "Got hr 0x%lx\n", hr);
    hr = IWMHeaderInfo3_GetCodecInfoCount(Header, &Codecs);
    ok(hr == NS_E_BUSY, "Got hr 0x%lx\n", hr);
    Count = 0;
    hr = IWMHeaderInfo3_GetAttributeIndices(Header, 0, L"Duration", NULL, NULL, &Count);
    ok(hr == NS_E_BUSY, "Got hr 0x%lx\n", hr);

    hr = IWMSyncReader_Open(Reader, g_Path);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    Count = 0x55;
    hr = IWMHeaderInfo3_GetMarkerCount(Header, &Count);
    ok(hr == S_OK && Count == 0, "Got hr 0x%lx, %u markers\n", hr, Count);
    NameLength = RTL_NUMBER_OF(Name);
    hr = IWMHeaderInfo3_GetMarker(Header, 0, Name, &NameLength, &Time);
    ok(hr == ASF_E_NOTFOUND, "Got hr 0x%lx\n", hr);
    Count = 0x55;
    hr = IWMHeaderInfo3_GetScriptCount(Header, &Count);
    ok(hr == S_OK && Count == 0, "Got hr 0x%lx, %u scripts\n", hr, Count);
    NameLength = RTL_NUMBER_OF(Name);
    DescriptionLength = RTL_NUMBER_OF(Description);
    hr = IWMHeaderInfo3_GetScript(Header, 0, Name, &NameLength, Description, &DescriptionLength, &Time);
    ok(hr == ASF_E_NOTFOUND, "Got hr 0x%lx\n", hr);

    Codecs = 0x55;
    hr = IWMHeaderInfo3_GetCodecInfoCount(Header, &Codecs);
    ok(hr == S_OK && Codecs == 1, "Got hr 0x%lx, %lu codecs\n", hr, Codecs);
    NameLength = DescriptionLength = Size = 0;
    hr = IWMHeaderInfo3_GetCodecInfo(Header, 0, &NameLength, NULL, &DescriptionLength, NULL, &CodecType, &Size, NULL);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(NameLength == 19 && DescriptionLength == 7 && Size == 0, "Got lengths %u, %u, %u\n", NameLength, DescriptionLength, Size);
    NameLength = RTL_NUMBER_OF(Name);
    DescriptionLength = RTL_NUMBER_OF(Description);
    Size = sizeof(Value);
    hr = IWMHeaderInfo3_GetCodecInfo(Header, 0, &NameLength, Name, &DescriptionLength, Description, &CodecType, &Size, Value);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok_wstr(Name, L"MPEG Audio Layer-3");
    ok_wstr(Description, L"56Kbps");
    ok(CodecType == WMT_CODECINFO_AUDIO, "Got type %d\n", CodecType);
    ok(Size == 0, "Got size %u\n", Size);
    NameLength = 5;
    DescriptionLength = RTL_NUMBER_OF(Description);
    hr = IWMHeaderInfo3_GetCodecInfo(Header, 0, &NameLength, Name, &DescriptionLength, Description, &CodecType, &Size, Value);
    ok(hr == ASF_E_BUFFERTOOSMALL, "Got hr 0x%lx\n", hr);
    NameLength = RTL_NUMBER_OF(Name);
    DescriptionLength = RTL_NUMBER_OF(Description);
    hr = IWMHeaderInfo3_GetCodecInfo(Header, 1, &NameLength, Name, &DescriptionLength, Description, &CodecType, &Size, Value);
    ok(hr == ASF_E_NOTFOUND, "Got hr 0x%lx\n", hr);

    hr = IWMHeaderInfo3_GetAttributeCountEx(Header, 0xffff, &Count);
    ok(hr == S_OK && Count >= 21, "Got hr 0x%lx, %u attributes\n", hr, Count);
    hr = IWMHeaderInfo3_GetAttributeCountEx(Header, 0, &Count);
    ok(hr == S_OK && Count >= 21, "Got hr 0x%lx, %u attributes\n", hr, Count);
    for (i = 0; i < Count; ++i)
    {
        NameLength = RTL_NUMBER_OF(Name);
        LongSize = sizeof(Value);
        Language = 0x55;
        hr = IWMHeaderInfo3_GetAttributeByIndexEx(Header, 0, i, Name, &NameLength, &Type, &Language, Value, &LongSize);
        ok(hr == S_OK, "%u: got hr 0x%lx\n", i, hr);
        ok(NameLength == lstrlenW(Name) + 1, "%u: got name length %u for %S\n", i, NameLength, Name);
        ok(Language == 0, "%u: got language %u\n", i, Language);
        ok(LongSize && LongSize < sizeof(Value), "%u: got size %lu\n", i, LongSize);
    }

    /* Players look up the attributes by name */
    Attributes = Count;
    hr = IWMHeaderInfo3_GetAttributeIndices(Header, 0, L"Duration", NULL, NULL, NULL);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    for (i = 0; i < 2; ++i)
    {
        WORD Stream = i ? 0xffff : 0;

        Count = 0;
        hr = IWMHeaderInfo3_GetAttributeIndices(Header, Stream, L"Duration", NULL, NULL, &Count);
        ok(hr == S_OK && Count == 1, "Got hr 0x%lx, %u attributes\n", hr, Count);
        Count = RTL_NUMBER_OF(Indices);
        Indices[0] = 0x55;
        hr = IWMHeaderInfo3_GetAttributeIndices(Header, Stream, L"duration", NULL, Indices, &Count);
        ok(hr == S_OK && Count == 1, "Got hr 0x%lx, %u attributes\n", hr, Count);
        ok(Indices[0] == 0, "Got index %u\n", Indices[0]);
        Count = RTL_NUMBER_OF(Indices);
        hr = IWMHeaderInfo3_GetAttributeIndices(Header, Stream, L"NoSuchName", NULL, Indices, &Count);
        ok(hr == S_OK && Count == 0, "Got hr 0x%lx, %u attributes\n", hr, Count);
    }
    Count = RTL_NUMBER_OF(Indices);
    hr = IWMHeaderInfo3_GetAttributeIndices(Header, 0, NULL, NULL, Indices, &Count);
    ok(hr == S_OK && Count == Attributes, "Got hr 0x%lx, %u attributes\n", hr, Count);
    ok(Indices[0] == 0 && Indices[7] == 7, "Got indices %u, %u\n", Indices[0], Indices[7]);
    memset(Indices, 0x55, sizeof(Indices));
    Count = 5;
    hr = IWMHeaderInfo3_GetAttributeIndices(Header, 0, NULL, NULL, Indices, &Count);
    ok(hr == NS_E_SDK_BUFFERTOOSMALL && Count == Attributes, "Got hr 0x%lx, %u attributes\n", hr, Count);
    ok(Indices[4] == 4 && Indices[5] == 0x5555, "Got indices %u, %u\n", Indices[4], Indices[5]);
    hr = IWMHeaderInfo3_GetAttributeIndices(Header, 0xffff, NULL, NULL, Indices, &Count);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    hr = IWMHeaderInfo3_GetAttributeIndices(Header, 0, L"", NULL, Indices, &Count);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    hr = IWMHeaderInfo3_GetAttributeIndices(Header, 1, L"Duration", NULL, Indices, &Count);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    Count = RTL_NUMBER_OF(Indices);
    Language = 0;
    hr = IWMHeaderInfo3_GetAttributeIndices(Header, 0, L"Duration", &Language, Indices, &Count);
    ok(hr == S_OK && Count == 1, "Got hr 0x%lx, %u attributes\n", hr, Count);
    Language = 1;
    hr = IWMHeaderInfo3_GetAttributeIndices(Header, 0, L"Duration", &Language, Indices, &Count);
    ok(hr == NS_E_INVALID_REQUEST, "Got hr 0x%lx\n", hr);

    IWMHeaderInfo3_Release(Header);
    IWMSyncReader_Release(Reader);
}

static void Test_SyncReader(void)
{
    BYTE Buffer[sizeof(WM_MEDIA_TYPE) + 256];
    WM_MEDIA_TYPE *Type = (WM_MEDIA_TYPE *)Buffer;
    QWORD Bytes, Begin, End;
    IWMOutputMediaProps *Props;
    IWMHeaderInfo *Header;
    IWMSyncReader *Reader;
    WAVEFORMATEX *Format;
    DWORD Count, Size;
    LONG Peak;
    HRESULT hr;

    hr = WMCreateSyncReader(NULL, 0, &Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMSyncReader_Open(Reader, g_Path);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (FAILED(hr))
    {
        IWMSyncReader_Release(Reader);
        return;
    }

    hr = IWMSyncReader_GetOutputCount(Reader, &Count);
    ok(hr == S_OK && Count == 1, "Got hr 0x%lx, %lu outputs\n", hr, Count);

    hr = IWMSyncReader_GetOutputProps(Reader, 0, &Props);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    Size = sizeof(Buffer);
    hr = IWMOutputMediaProps_GetMediaType(Props, Type, &Size);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    IWMOutputMediaProps_Release(Props);
    ok(IsEqualGUID(&Type->majortype, &MEDIATYPE_Audio), "Not an audio type\n");
    ok(IsEqualGUID(&Type->subtype, &MEDIASUBTYPE_PCM), "Not a PCM type\n");
    Format = (WAVEFORMATEX *)Type->pbFormat;
    ok(Format->nSamplesPerSec == 22050, "Got %lu Hz\n", Format->nSamplesPerSec);
    ok(Format->nChannels == 2, "Got %u channels\n", Format->nChannels);
    ok(Format->wBitsPerSample == 16, "Got %u bits\n", Format->wBitsPerSample);

    hr = IWMSyncReader_QueryInterface(Reader, &IID_IWMHeaderInfo, (void **)&Header);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    Test_Attributes(Header);
    IWMHeaderInfo_Release(Header);

    ExpectAudio(Reader, 0, 88200);

    hr = IWMSyncReader_SetRange(Reader, 5000000, 0);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectAudio(Reader, 5000000, 88200);

    hr = IWMSyncReader_SetRange(Reader, 5000000, 2000000);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ReadAll(Reader, &Bytes, &Begin, &End, &Peak);
    ok(Begin == 5000000, "Started at %I64u\n", Begin);
    ok(End >= 7000000 && End < 7600000, "Ended at %I64u\n", End);

    /* Reading compressed samples returns every byte of the frames */
    hr = IWMSyncReader_SetReadStreamSamples(Reader, 1, TRUE);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMSyncReader_SetRange(Reader, 0, 0);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ReadAll(Reader, &Bytes, &Begin, &End, &Peak);
    ok(Begin == 0, "Started at %I64u\n", Begin);
    ok(End > DURATION - SECOND / 10 && End < DURATION + SECOND / 10, "Ended at %I64u\n", End);
    ok(Bytes > 9200 && Bytes <= 9636, "Got %I64u bytes\n", Bytes);

    hr = IWMSyncReader_SetReadStreamSamples(Reader, 1, FALSE);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMSyncReader_SetRange(Reader, 0, 0);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectAudio(Reader, 0, 88200);

    /* Other output formats. Native miscounts some of them when they are not taken from its list. */
    SetFormat(Reader, 44100, 2, 16);
    ExpectAudio(Reader, 0, 176400);
    SetFormat(Reader, 48000, 1, 16);
    ExpectAudio(Reader, 0, 96000);

    IWMSyncReader_Close(Reader);
    IWMSyncReader_Release(Reader);
}

static void Test_OtherFiles(void)
{
    static const BYTE Tag[10 + 300] = { 'I', 'D', '3', 3, 0, 0, 0, 0, 2, 44 };
    static const BYTE Riff[64] = "RIFF\0\1\0\0AVI LIST";
    static BYTE Text[4096];
    IWMSyncReader *Reader;
    LONG Peak;
    QWORD Bytes, Begin, End;
    HRESULT hr;

    hr = WMCreateSyncReader(NULL, 0, &Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    FillMemory(Text, sizeof(Text), 'a');
    WriteTestFile(L"wmvtest2.mp3", Text, sizeof(Text), 0);
    hr = IWMSyncReader_Open(Reader, g_Path);
    ok(hr == NS_E_UNRECOGNIZED_STREAM_TYPE, "Got hr 0x%lx\n", hr);

    WriteTestFile(L"wmvtest2.mp3", NULL, 0, 0);
    hr = IWMSyncReader_Open(Reader, g_Path);
    ok(hr == NS_E_INVALID_DATA, "Got hr 0x%lx\n", hr);

    WriteTestFile(L"wmvtest2.avi", Riff, sizeof(Riff), MAXDWORD);
    hr = IWMSyncReader_Open(Reader, g_Path);
    ok(FAILED(hr), "Got hr 0x%lx\n", hr);
    IWMSyncReader_Close(Reader);
    DeleteFileW(g_Path);

    /* An ID3v2 tag before the audio */
    WriteTestFile(L"wmvtest2.mp3", Tag, sizeof(Tag), MAXDWORD);
    hr = IWMSyncReader_Open(Reader, g_Path);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ReadAll(Reader, &Bytes, &Begin, &End, &Peak);
        ok(Bytes > 110000 && Bytes < 130000, "Got %I64u bytes\n", Bytes);
        ok(Peak > 1000, "The audio is silent, peak %ld\n", Peak);
    }

    IWMSyncReader_Release(Reader);
    DeleteFileW(g_Path);
}

#define ExpectBool(Method, Hr, Value) \
do { \
    BOOL _Value = 0x55; \
    hr = IWMReaderAdvanced4_##Method(Advanced, &_Value); \
    ok(hr == (Hr), #Method " returned 0x%lx\n", hr); \
    ok(_Value == (Value), #Method " gave %d\n", _Value); \
} while (0)

/* Some of the settings change how native plays the file, so this has a reader of its own */
static void Test_OutputSettings(void)
{
    static const struct
    {
        PCWSTR Name;
        WMT_ATTR_DATATYPE Type;
        DWORD Default;
        HRESULT GetHr, SetHr;
    }
    Settings[] =
    {
        { L"JustInTimeDecode",        WMT_TYPE_BOOL,  0,        S_OK,                 S_OK },
        { L"SingleOutputBuffer",      WMT_TYPE_BOOL,  0,        S_OK,                 S_OK },
        { L"DeliverOnReceive",        WMT_TYPE_BOOL,  0,        S_OK,                 S_OK },
        { L"EnableDiscreteOutput",    WMT_TYPE_BOOL,  0,        S_OK,                 S_OK },
        { L"SpeakerConfig",           WMT_TYPE_DWORD, MAXDWORD, S_OK,                 S_OK },
        { L"DynamicRangeControl",     WMT_TYPE_DWORD, MAXDWORD, S_OK,                 S_OK },
        { L"DedicatedDeliveryThread", WMT_TYPE_BOOL,  0,        E_INVALIDARG,         S_OK },
        { L"EnableWMAProSPDIFOutput", WMT_TYPE_BOOL,  0,        E_INVALIDARG,         S_OK },
        { L"StreamLanguage",          WMT_TYPE_WORD,  0,        NS_E_INVALID_REQUEST, S_OK },
        { L"VideoSampleDurations",    WMT_TYPE_BOOL,  0,        E_INVALIDARG,         E_INVALIDARG },
        { L"SoftwareScaling",         WMT_TYPE_BOOL,  0,        E_INVALIDARG,         E_INVALIDARG },
        { L"Nonexistent",             WMT_TYPE_BOOL,  0,        E_INVALIDARG,         E_INVALIDARG },
    };
    static const DWORD One = 1;
    IWMReaderAdvanced4 *Advanced;
    IWMReader *Reader;
    WMT_ATTR_DATATYPE Type;
    DWORD Value;
    WORD Length, Size;
    HRESULT hr;
    ULONG i;

    hr = WMCreateReader(NULL, WMT_RIGHT_PLAYBACK, &Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMReader_QueryInterface(Reader, &IID_IWMReaderAdvanced4, (void **)&Advanced);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMReader_Open(Reader, g_Path, &g_Callback, (PVOID)1);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_OPENED, S_OK, (PVOID)1);

    for (i = 0; i < RTL_NUMBER_OF(Settings); ++i)
    {
        winetest_push_context("%S", Settings[i].Name);
        Size = Settings[i].Type == WMT_TYPE_WORD ? sizeof(WORD) : sizeof(DWORD);
        Length = sizeof(Value);
        hr = IWMReaderAdvanced4_GetOutputSetting(Advanced, 0, Settings[i].Name, &Type, (BYTE *)&Value, &Length);
        ok(hr == Settings[i].GetHr, "Got hr 0x%lx\n", hr);
        if (hr == S_OK)
        {
            ok(Type == Settings[i].Type, "Got type %d\n", Type);
            ok(Length == Size, "Got length %u\n", Length);
            ok(Value == Settings[i].Default, "Got value %lu\n", Value);
        }

        hr = IWMReaderAdvanced4_SetOutputSetting(Advanced, 0, Settings[i].Name, WMT_TYPE_QWORD, (BYTE *)&One, Size);
        ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
        hr = IWMReaderAdvanced4_SetOutputSetting(Advanced, 1, Settings[i].Name, Settings[i].Type, (BYTE *)&One, Size);
        ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
        hr = IWMReaderAdvanced4_SetOutputSetting(Advanced, 0, Settings[i].Name, Settings[i].Type, (BYTE *)&One, Size);
        ok(hr == Settings[i].SetHr, "Got hr 0x%lx\n", hr);
        if (hr == S_OK && Settings[i].GetHr == S_OK)
        {
            Length = sizeof(Value);
            hr = IWMReaderAdvanced4_GetOutputSetting(Advanced, 0, Settings[i].Name, &Type, (BYTE *)&Value, &Length);
            ok(hr == S_OK && Value == 1, "Got hr 0x%lx, value %lu\n", hr, Value);
        }
        winetest_pop_context();
    }

    hr = IWMReader_Close(Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    IWMReaderAdvanced4_Release(Advanced);
    IWMReader_Release(Reader);
    /* Native reports an error for some of the settings before WMT_CLOSED */
    g_StatusCount = 0;
}

static void Test_ClosedReader(IWMReader *Reader, IWMReaderAdvanced4 *Advanced)
{
    WM_READER_STATISTICS Statistics = { sizeof(Statistics) };
    WMT_PLAY_MODE Mode;
    WCHAR Buffer[MAX_PATH];
    DWORD Percent, Length;
    QWORD Time;
    double Factor;
    HRESULT hr;

    ExpectBool(GetUserProvidedClock, NS_E_INVALID_REQUEST, 0x55);
    ExpectBool(GetManualStreamSelection, NS_E_INVALID_REQUEST, 0x55);
    ExpectBool(IsUsingFastCache, S_OK, FALSE);
    hr = IWMReaderAdvanced4_SetOutputSetting(Advanced, 0, L"JustInTimeDecode", WMT_TYPE_BOOL,
                                             (const BYTE *)&(BOOL){ TRUE }, sizeof(BOOL));
    ok(hr == E_UNEXPECTED, "Got hr 0x%lx\n", hr);
    ExpectBool(CanSaveFileAs, S_OK, FALSE);
    hr = IWMReaderAdvanced4_SetUserProvidedClock(Advanced, TRUE);
    ok(hr == NS_E_INVALID_REQUEST, "Got hr 0x%lx\n", hr);
    hr = IWMReaderAdvanced4_SetManualStreamSelection(Advanced, TRUE);
    ok(hr == NS_E_INVALID_REQUEST, "Got hr 0x%lx\n", hr);
    hr = IWMReaderAdvanced4_GetStatistics(Advanced, &Statistics);
    ok(hr == NS_E_INVALID_REQUEST, "Got hr 0x%lx\n", hr);
    Length = RTL_NUMBER_OF(Buffer);
    hr = IWMReaderAdvanced4_GetProtocolName(Advanced, Buffer, &Length);
    ok(hr == ASF_E_INVALIDSTATE, "Got hr 0x%lx\n", hr);
    hr = IWMReaderAdvanced4_GetURL(Advanced, Buffer, &Length);
    ok(hr == ASF_E_INVALIDSTATE, "Got hr 0x%lx\n", hr);
    hr = IWMReaderAdvanced4_GetMaxOutputSampleSize(Advanced, 0, &Length);
    ok(hr == ASF_E_INVALIDSTATE, "Got hr 0x%lx\n", hr);
    hr = IWMReaderAdvanced4_GetBufferProgress(Advanced, &Percent, &Time);
    ok(hr == S_OK && !Percent && !Time, "Got hr 0x%lx, %lu%%\n", hr, Percent);
    hr = IWMReaderAdvanced4_GetMaxSpeedFactor(Advanced, &Factor);
    ok(hr == S_OK && Factor == 0.0, "Got hr 0x%lx\n", hr);
    hr = IWMReaderAdvanced4_GetPlayMode(Advanced, &Mode);
    ok(hr == S_OK && Mode == WMT_PLAY_MODE_AUTOSELECT, "Got hr 0x%lx, mode %d\n", hr, Mode);
    hr = IWMReader_Pause(Reader);
    ok(hr == E_UNEXPECTED, "Got hr 0x%lx\n", hr);
    hr = IWMReader_Resume(Reader);
    ok(hr == E_UNEXPECTED, "Got hr 0x%lx\n", hr);
}

static void Test_AsyncReader(void)
{
    WM_READER_STATISTICS Statistics = { sizeof(Statistics) };
    IWMReaderAdvanced4 *Advanced;
    IWMReader *Reader;
    WMT_PLAY_MODE Mode;
    WCHAR Buffer[MAX_PATH];
    DWORD Length, Tick;
    double Factor;
    LONG Samples;
    WORD Count;
    HRESULT hr;

    hr = WMCreateReader(NULL, WMT_RIGHT_PLAYBACK, &Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMReader_QueryInterface(Reader, &IID_IWMReaderAdvanced4, (void **)&Advanced);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    Test_ClosedReader(Reader, Advanced);

    /* Settings which are kept without an open file */
    ExpectBool(GetReceiveSelectionCallbacks, S_OK, FALSE);
    ExpectBool(GetLogClientID, S_OK, FALSE);
    hr = IWMReaderAdvanced4_SetReceiveSelectionCallbacks(Advanced, TRUE);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMReaderAdvanced4_SetLogClientID(Advanced, TRUE);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectBool(GetReceiveSelectionCallbacks, S_OK, TRUE);
    ExpectBool(GetLogClientID, S_OK, TRUE);
    hr = IWMReaderAdvanced4_GetReceiveSelectionCallbacks(Advanced, NULL);
    ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);
    hr = IWMReaderAdvanced4_GetLogClientID(Advanced, NULL);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    hr = IWMReaderAdvanced4_SetPlayMode(Advanced, 99);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    hr = IWMReaderAdvanced4_SetPlayMode(Advanced, WMT_PLAY_MODE_AUTOSELECT);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMReaderAdvanced4_SetClientInfo(Advanced, NULL);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    hr = IWMReaderAdvanced4_AddLogParam(Advanced, L"a", L"b", L"c");
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMReaderAdvanced4_SendLogParams(Advanced);
    ok(hr == S_FALSE, "Got hr 0x%lx\n", hr);
    hr = IWMReaderAdvanced4_NotifyLateDelivery(Advanced, 1000);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    hr = IWMReader_Open(Reader, g_Path, &g_Callback, (PVOID)1);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (FAILED(hr))
        goto Cleanup;
    ExpectStatus(WMT_OPENED, S_OK, (PVOID)1);

    ExpectBool(GetUserProvidedClock, S_OK, FALSE);
    ExpectBool(GetManualStreamSelection, S_OK, FALSE);
    hr = IWMReaderAdvanced4_SetManualStreamSelection(Advanced, TRUE);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectBool(GetManualStreamSelection, S_OK, TRUE);
    ExpectBool(CanSaveFileAs, S_OK, FALSE);
    hr = IWMReaderAdvanced4_GetPlayMode(Advanced, &Mode);
    ok(hr == S_OK && Mode == WMT_PLAY_MODE_LOCAL, "Got hr 0x%lx, mode %d\n", hr, Mode);
    hr = IWMReaderAdvanced4_GetStatistics(Advanced, &Statistics);
    ok(hr == S_OK && Statistics.wQuality == 100, "Got hr 0x%lx, quality %u\n", hr, Statistics.wQuality);
    hr = IWMReaderAdvanced4_GetLanguageCount(Advanced, 0, &Count);
    ok(hr == S_OK && Count == 1, "Got hr 0x%lx, %u languages\n", hr, Count);
    hr = IWMReaderAdvanced4_GetMaxSpeedFactor(Advanced, &Factor);
    ok(hr == S_OK && Factor == DBL_MAX, "Got hr 0x%lx\n", hr);
    Length = 0x55;
    hr = IWMReaderAdvanced4_GetProtocolName(Advanced, NULL, &Length);
    ok(hr == S_OK && Length == 5, "Got hr 0x%lx, length %lu\n", hr, Length);
    Length = 2;
    hr = IWMReaderAdvanced4_GetProtocolName(Advanced, Buffer, &Length);
    ok(hr == ASF_E_BUFFERTOOSMALL && Length == 5, "Got hr 0x%lx, length %lu\n", hr, Length);
    hr = IWMReaderAdvanced4_GetProtocolName(Advanced, Buffer, &Length);
    ok(hr == S_OK && !lstrcmpW(Buffer, L"file"), "Got hr 0x%lx, %S\n", hr, Buffer);
    Length = RTL_NUMBER_OF(Buffer);
    hr = IWMReaderAdvanced4_GetURL(Advanced, Buffer, &Length);
    ok(hr == S_OK && !lstrcmpiW(Buffer, g_Path), "Got hr 0x%lx, %S\n", hr, Buffer);
    ok(Length == lstrlenW(g_Path) + 1, "Got length %lu\n", Length);

    /* Pausing and resuming without playing succeed, and report the error */
    hr = IWMReader_Pause(Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_ERROR, E_UNEXPECTED, (PVOID)1);
    hr = IWMReader_Resume(Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_ERROR, E_UNEXPECTED, (PVOID)1);

    /* Samples stop while paused, and continue where they stopped */
    hr = IWMReader_Start(Reader, 0, 0, 1.0f, (PVOID)2);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_STARTED, S_OK, (PVOID)2);
    WaitSamples(3);
    hr = IWMReader_Pause(Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMReader_Pause(Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    Sleep(100);
    Samples = g_Samples;
    Sleep(400);
    ok(g_Samples == Samples, "%ld samples arrived while paused\n", g_Samples - Samples);
    ok(g_LastTime < 6000000, "Played up to %I64u\n", g_LastTime);
    ok(!g_StatusCount, "Got status %d\n", g_Status[0]);
    hr = IWMReader_Resume(Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_END_OF_STREAMING, S_OK, (PVOID)2);
    ExpectStatus(WMT_EOF, S_OK, (PVOID)2);
    ok(g_LastTime > DURATION - SECOND / 5, "Played up to %I64u\n", g_LastTime);

    /* Starting in the middle does not wait for the time before it */
    g_Samples = 0;
    Tick = GetTickCount();
    hr = IWMReader_Start(Reader, 9000000, 0, 1.0f, (PVOID)3);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_STARTED, S_OK, (PVOID)3);
    WaitSamples(1);
    ok(g_FirstTime == 9000000, "Got time %I64u\n", g_FirstTime);
    ok(g_FirstTick - Tick < 500, "The first sample took %lu ms\n", g_FirstTick - Tick);

    hr = IWMReader_Stop(Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_STOPPED, S_OK, (PVOID)3);
    hr = IWMReader_Pause(Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_ERROR, E_UNEXPECTED, (PVOID)3);

    /* There is no current position after stopping */
    hr = IWMReader_Start(Reader, WM_START_CURRENTPOSITION, 0, 1.0f, (PVOID)4);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_STARTED, NS_E_INVALID_REQUEST, (PVOID)3);

    hr = IWMReader_Start(Reader, 0, 0, 1.0f, (PVOID)5);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_STARTED, S_OK, (PVOID)5);

    /* Closing while paused does not hang */
    hr = IWMReader_Pause(Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMReader_Close(Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_CLOSED, S_OK, (PVOID)5);

    Test_ClosedReader(Reader, Advanced);

Cleanup:
    IWMReaderAdvanced4_Release(Advanced);
    IWMReader_Release(Reader);
}

static void Test_StartAtPosition(void)
{
    static const struct
    {
        QWORD Start;
        WMT_OFFSET_FORMAT Format;
        float Rate;
    }
    Refused[] =
    {
        { 0, WMT_OFFSET_FORMAT_100NS, 0.0f },
        { 0, WMT_OFFSET_FORMAT_100NS, 2.0f },
        { 0, WMT_OFFSET_FORMAT_100NS, -1.0f },
        { 0, WMT_OFFSET_FORMAT_FRAME_NUMBERS, 1.0f },
        { 0, WMT_OFFSET_FORMAT_TIMECODE, 1.0f },
        { 5 * SECOND, WMT_OFFSET_FORMAT_100NS, 1.0f },
    };
    IWMReaderAdvanced4 *Advanced;
    IWMReader *Reader;
    QWORD Start = 0, Duration = 0;
    WCHAR Language[16];
    WORD Length;
    HRESULT hr;
    ULONG i;

    hr = WMCreateReader(NULL, WMT_RIGHT_PLAYBACK, &Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMReader_QueryInterface(Reader, &IID_IWMReaderAdvanced4, (void **)&Advanced);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    hr = IWMReaderAdvanced4_StartAtPosition(Advanced, 0, &Start, &Duration, WMT_OFFSET_FORMAT_100NS, 1.0f, NULL);
    ok(hr == NS_E_INVALID_REQUEST, "Got hr 0x%lx\n", hr);
    Length = RTL_NUMBER_OF(Language);
    hr = IWMReaderAdvanced4_GetLanguage(Advanced, 0, 0, Language, &Length);
    ok(hr == E_UNEXPECTED, "Got hr 0x%lx\n", hr);

    hr = IWMReader_Open(Reader, g_Path, &g_Callback, (PVOID)1);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_OPENED, S_OK, (PVOID)1);

    Length = 0;
    hr = IWMReaderAdvanced4_GetLanguage(Advanced, 0, 0, NULL, &Length);
    ok(hr == S_OK && Length == 6, "Got hr 0x%lx, length %u\n", hr, Length);
    Length = RTL_NUMBER_OF(Language);
    hr = IWMReaderAdvanced4_GetLanguage(Advanced, 0, 0, Language, &Length);
    ok(hr == S_OK && Length == 6, "Got hr 0x%lx, length %u\n", hr, Length);
    ok_wstr(Language, L"en-us");
    Length = 2;
    hr = IWMReaderAdvanced4_GetLanguage(Advanced, 0, 0, Language, &Length);
    ok(hr == NS_E_SDK_BUFFERTOOSMALL && Length == 6, "Got hr 0x%lx, length %u\n", hr, Length);
    Length = RTL_NUMBER_OF(Language);
    hr = IWMReaderAdvanced4_GetLanguage(Advanced, 0, 1, Language, &Length);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    hr = IWMReaderAdvanced4_GetLanguage(Advanced, 1, 0, Language, &Length);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);

    for (i = 0; i < RTL_NUMBER_OF(Refused); ++i)
    {
        Start = Refused[i].Start;
        hr = IWMReaderAdvanced4_StartAtPosition(Advanced, 0, &Start, &Duration, Refused[i].Format, Refused[i].Rate, NULL);
        ok(hr == NS_E_INVALID_REQUEST, "%lu: got hr 0x%lx\n", i, hr);
    }

    Start = SECOND / 2;
    hr = IWMReaderAdvanced4_StartAtPosition(Advanced, 0, &Start, &Duration, WMT_OFFSET_FORMAT_100NS, 1.0f, (PVOID)2);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_STARTED, S_OK, (PVOID)2);
    ExpectStatus(WMT_END_OF_STREAMING, S_OK, (PVOID)2);
    ExpectStatus(WMT_EOF, S_OK, (PVOID)2);

    hr = IWMReader_Close(Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_CLOSED, S_OK, (PVOID)2);
    IWMReaderAdvanced4_Release(Advanced);
    IWMReader_Release(Reader);
}

static void Test_TryOutputProps(void)
{
    static const struct
    {
        DWORD Rate;
        WORD Channels, Bits;
    }
    Formats[] = { { 22050, 2, 16 }, { 22050, 1, 16 }, { 22050, 2, 8 }, { 44100, 2, 16 }, { 48000, 2, 16 } };
    BYTE Buffer[sizeof(WM_MEDIA_TYPE) + 256];
    WM_MEDIA_TYPE *Type = (WM_MEDIA_TYPE *)Buffer;
    IWMReaderTypeNegotiation *Negotiation;
    IWMOutputMediaProps *Props;
    WAVEFORMATEX *Format;
    IWMReader *Reader;
    DWORD Size;
    HRESULT hr;
    ULONG i;

    hr = WMCreateReader(NULL, WMT_RIGHT_PLAYBACK, &Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMReader_QueryInterface(Reader, &IID_IWMReaderTypeNegotiation, (void **)&Negotiation);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    hr = IWMReaderTypeNegotiation_TryOutputProps(Negotiation, 0, NULL);
    ok(hr == E_UNEXPECTED, "Got hr 0x%lx\n", hr);

    hr = IWMReader_Open(Reader, g_Path, &g_Callback, (PVOID)1);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_OPENED, S_OK, (PVOID)1);

    for (i = 0; i < RTL_NUMBER_OF(Formats); ++i)
    {
        winetest_push_context("%lu Hz, %u channels, %u bits", Formats[i].Rate, Formats[i].Channels, Formats[i].Bits);
        hr = IWMReader_GetOutputProps(Reader, 0, &Props);
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
        Size = sizeof(Buffer);
        hr = IWMOutputMediaProps_GetMediaType(Props, Type, &Size);
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
        Format = (WAVEFORMATEX *)Type->pbFormat;

        /* Trying a format does not select it */
        ok(Format->nSamplesPerSec == 22050, "Got %lu Hz\n", Format->nSamplesPerSec);
        ok(Format->nChannels == 2, "Got %u channels\n", Format->nChannels);
        ok(Format->wBitsPerSample == 16, "Got %u bits\n", Format->wBitsPerSample);

        Format->nSamplesPerSec = Formats[i].Rate;
        Format->nChannels = Formats[i].Channels;
        Format->wBitsPerSample = Formats[i].Bits;
        Format->nBlockAlign = Format->nChannels * Format->wBitsPerSample / 8;
        Format->nAvgBytesPerSec = Format->nSamplesPerSec * Format->nBlockAlign;
        Type->lSampleSize = Format->nBlockAlign;
        hr = IWMOutputMediaProps_SetMediaType(Props, Type);
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);

        hr = IWMReaderTypeNegotiation_TryOutputProps(Negotiation, 0, Props);
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
        hr = IWMReaderTypeNegotiation_TryOutputProps(Negotiation, 1, Props);
        ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
        IWMOutputMediaProps_Release(Props);
        winetest_pop_context();
    }

    hr = IWMReader_Close(Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_CLOSED, S_OK, (PVOID)1);
    IWMReaderTypeNegotiation_Release(Negotiation);
    IWMReader_Release(Reader);
}

static void Test_Clocks(void)
{
    IWMReaderStreamClock *StreamClock;
    IWMReaderAdvanced4 *Advanced;
    IReferenceClock *Clock;
    IWMReader *Reader;
    REFERENCE_TIME Now, Later;
    QWORD Time, Time2;
    DWORD_PTR Cookie;
    DWORD Tick, Id, Id2;
    HANDLE Event;
    HRESULT hr;

    hr = WMCreateReader(NULL, WMT_RIGHT_PLAYBACK, &Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMReader_QueryInterface(Reader, &IID_IWMReaderStreamClock, (void **)&StreamClock);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMReader_QueryInterface(Reader, &IID_IReferenceClock, (void **)&Clock);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMReader_QueryInterface(Reader, &IID_IWMReaderAdvanced4, (void **)&Advanced);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    /* The reference clock works without a file */
    hr = IReferenceClock_GetTime(Clock, &Now);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    Tick = GetTickCount();
    Cookie = 0;
    hr = IReferenceClock_AdviseTime(Clock, Now, SECOND / 5, (HEVENT)Event, &Cookie);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(Cookie != 0, "Got no cookie\n");
    ok(WaitForSingleObject(Event, 2000) == WAIT_OBJECT_0, "The event is not set\n");
    Tick = GetTickCount() - Tick;
    ok(Tick >= 150 && Tick < 1000, "The event was set after %lu ms\n", Tick);
    hr = IReferenceClock_GetTime(Clock, &Later);
    ok(hr == S_OK && Later > Now, "Got hr 0x%lx, time %I64d after %I64d\n", hr, Later, Now);
    hr = IReferenceClock_AdviseTime(Clock, Later, SECOND / 2, (HEVENT)Event, &Cookie);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IReferenceClock_Unadvise(Clock, Cookie);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(WaitForSingleObject(Event, 800) == WAIT_TIMEOUT, "The event is set\n");
    hr = IReferenceClock_Unadvise(Clock, 0x7777);
    ok(hr == E_FAIL, "Got hr 0x%lx\n", hr);
    hr = IReferenceClock_AdvisePeriodic(Clock, Later, SECOND, (HSEMAPHORE)Event, &Cookie);
    ok(hr == E_NOTIMPL, "Got hr 0x%lx\n", hr);
    CloseHandle(Event);

    hr = IWMReaderAdvanced4_StopBuffering(Advanced);
    ok(hr == E_UNEXPECTED, "Got hr 0x%lx\n", hr);

    hr = IWMReader_Open(Reader, g_Path, &g_Callback, (PVOID)1);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_OPENED, S_OK, (PVOID)1);
    hr = IWMReaderAdvanced4_Preroll(Advanced, 0, 0, 1.0f);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_PREROLL_READY, S_OK, (PVOID)1);
    ExpectStatus(WMT_PREROLL_COMPLETE, S_OK, (PVOID)1);

    /* Timers are reported in the order of their times */
    hr = IWMReader_Start(Reader, 0, 0, 1.0f, (PVOID)2);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_STARTED, S_OK, (PVOID)2);
    hr = IWMReaderStreamClock_SetTimer(StreamClock, SECOND * 6 / 10, (PVOID)0x60, &Id);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMReaderStreamClock_SetTimer(StreamClock, SECOND * 4 / 10, (PVOID)0x40, &Id2);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(Id2 != Id, "Got the same id\n");
    ExpectStatus(WMT_TIMER, S_OK, (PVOID)0x40);
    hr = IWMReaderStreamClock_GetTime(StreamClock, &Time);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(Time > SECOND * 3 / 10 && Time < SECOND * 6 / 10, "Got time %I64u\n", Time);
    ExpectStatus(WMT_TIMER, S_OK, (PVOID)0x60);

    /* The clock stands still while paused */
    hr = IWMReader_Pause(Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    IWMReaderStreamClock_GetTime(StreamClock, &Time);
    Sleep(100);
    IWMReaderStreamClock_GetTime(StreamClock, &Time2);
    ok(Time == Time2, "Got times %I64u, %I64u\n", Time, Time2);
    hr = IWMReader_Resume(Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_END_OF_STREAMING, S_OK, (PVOID)2);
    ExpectStatus(WMT_EOF, S_OK, (PVOID)2);

    hr = IWMReader_Close(Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_CLOSED, S_OK, (PVOID)2);
    IWMReaderAdvanced4_Release(Advanced);
    IReferenceClock_Release(Clock);
    IWMReaderStreamClock_Release(StreamClock);
    IWMReader_Release(Reader);
}

static HRESULT WINAPI AdvancedCallback_QueryInterface(IWMReaderCallbackAdvanced *This, REFIID Iid, void **Out)
{
    return IWMReaderCallback_QueryInterface(&g_Callback, Iid, Out);
}

static ULONG WINAPI AdvancedCallback_AddRef(IWMReaderCallbackAdvanced *This)
{
    return 2;
}

static ULONG WINAPI AdvancedCallback_Release(IWMReaderCallbackAdvanced *This)
{
    return 1;
}

static HRESULT WINAPI AdvancedCallback_OnStreamSample(IWMReaderCallbackAdvanced *This, WORD Stream, QWORD Time,
                                                      QWORD Duration, DWORD Flags, INSSBuffer *Sample, void *Context)
{
    return S_OK;
}

static HRESULT WINAPI AdvancedCallback_OnTime(IWMReaderCallbackAdvanced *This, QWORD Time, void *Context)
{
    return S_OK;
}

static HRESULT WINAPI AdvancedCallback_OnStreamSelection(IWMReaderCallbackAdvanced *This, WORD Count, WORD *Streams,
                                                         WMT_STREAM_SELECTION *Selections, void *Context)
{
    return S_OK;
}

static HRESULT WINAPI AdvancedCallback_OnOutputPropsChanged(IWMReaderCallbackAdvanced *This, DWORD Output,
                                                            WM_MEDIA_TYPE *Type, void *Context)
{
    return S_OK;
}

static HRESULT WINAPI AdvancedCallback_Allocate(IWMReaderCallbackAdvanced *This, WORD Stream, DWORD Size,
                                                INSSBuffer **Sample, void *Context)
{
    return E_NOTIMPL;
}

/* An allocator which only hands out its buffer after another thread has used the reader. A player does
 * this when it waits for a free buffer, while its window thread asks for the attributes of the file. */
static BYTE g_BufferData[65536];
static DWORD g_BufferLength;
static IWMReader *g_AllocReader;
static LONG g_Allocations;

static HRESULT WINAPI Buffer_QueryInterface(INSSBuffer *This, REFIID Iid, void **Out)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_INSSBuffer))
    {
        *Out = This;
        return S_OK;
    }
    *Out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Buffer_AddRef(INSSBuffer *This)
{
    return 2;
}

static ULONG WINAPI Buffer_Release(INSSBuffer *This)
{
    return 1;
}

static HRESULT WINAPI Buffer_GetLength(INSSBuffer *This, DWORD *Length)
{
    *Length = g_BufferLength;
    return S_OK;
}

static HRESULT WINAPI Buffer_SetLength(INSSBuffer *This, DWORD Length)
{
    g_BufferLength = Length;
    return S_OK;
}

static HRESULT WINAPI Buffer_GetMaxLength(INSSBuffer *This, DWORD *Length)
{
    *Length = sizeof(g_BufferData);
    return S_OK;
}

static HRESULT WINAPI Buffer_GetBuffer(INSSBuffer *This, BYTE **Data)
{
    *Data = g_BufferData;
    return S_OK;
}

static HRESULT WINAPI Buffer_GetBufferAndLength(INSSBuffer *This, BYTE **Data, DWORD *Length)
{
    *Data = g_BufferData;
    *Length = g_BufferLength;
    return S_OK;
}

static INSSBufferVtbl g_BufferVtbl =
{
    Buffer_QueryInterface,
    Buffer_AddRef,
    Buffer_Release,
    Buffer_GetLength,
    Buffer_SetLength,
    Buffer_GetMaxLength,
    Buffer_GetBuffer,
    Buffer_GetBufferAndLength,
};
static INSSBuffer g_Buffer = { &g_BufferVtbl };

static DWORD WINAPI UseReaderThread(void *Arg)
{
    IWMHeaderInfo3 *Header;
    WORD Count = 0;
    DWORD Outputs = 0;
    HRESULT hr;

    hr = IWMReader_QueryInterface(g_AllocReader, &IID_IWMHeaderInfo3, (void **)&Header);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMHeaderInfo3_GetAttributeCount(Header, 0, &Count);
    ok(hr == S_OK && Count, "Got hr 0x%lx, %u attributes\n", hr, Count);
    Count = 0;
    hr = IWMHeaderInfo3_GetAttributeIndices(Header, 0, L"Duration", NULL, NULL, &Count);
    ok(hr == S_OK && Count == 1, "Got hr 0x%lx, %u attributes\n", hr, Count);
    IWMHeaderInfo3_Release(Header);
    hr = IWMReader_GetOutputCount(g_AllocReader, &Outputs);
    ok(hr == S_OK && Outputs == 1, "Got hr 0x%lx, %lu outputs\n", hr, Outputs);
    return 0;
}

static HRESULT WINAPI AdvancedCallback_AllocateForOutput(IWMReaderCallbackAdvanced *This, DWORD Output, DWORD Size,
                                                         INSSBuffer **Sample, void *Context)
{
    HANDLE Thread;

    if (!g_AllocReader)
        return E_NOTIMPL;

    if (InterlockedIncrement(&g_Allocations) <= 2)
    {
        Thread = CreateThread(NULL, 0, UseReaderThread, NULL, 0, NULL);
        ok(WaitForSingleObject(Thread, 3000) == WAIT_OBJECT_0, "The reader cannot be used during an allocation\n");
        CloseHandle(Thread);
    }
    ok(Size <= sizeof(g_BufferData), "Got size %lu\n", Size);
    g_BufferLength = Size;
    *Sample = &g_Buffer;
    return S_OK;
}

static IWMReaderCallbackAdvancedVtbl g_AdvancedCallbackVtbl =
{
    AdvancedCallback_QueryInterface,
    AdvancedCallback_AddRef,
    AdvancedCallback_Release,
    AdvancedCallback_OnStreamSample,
    AdvancedCallback_OnTime,
    AdvancedCallback_OnStreamSelection,
    AdvancedCallback_OnOutputPropsChanged,
    AdvancedCallback_Allocate,
    AdvancedCallback_AllocateForOutput,
};
static IWMReaderCallbackAdvanced g_AdvancedCallback = { &g_AdvancedCallbackVtbl };

/* Media players drive the clock themselves, and ask for everything at once */
static void Test_UserClock(void)
{
    IWMReaderAdvanced4 *Advanced;
    IWMReader *Reader;
    DWORD Tick;
    HRESULT hr;

    hr = WMCreateReader(NULL, WMT_RIGHT_PLAYBACK, &Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMReader_QueryInterface(Reader, &IID_IWMReaderAdvanced4, (void **)&Advanced);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    g_Advanced = &g_AdvancedCallback;
    hr = IWMReader_Open(Reader, g_Path, &g_Callback, (PVOID)1);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_OPENED, S_OK, (PVOID)1);
    hr = IWMReaderAdvanced4_SetUserProvidedClock(Advanced, TRUE);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    InterlockedExchange(&g_Samples, 0);
    Tick = GetTickCount();
    hr = IWMReader_Start(Reader, 0, 0, 1.0f, (PVOID)2);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_STARTED, S_OK, (PVOID)2);
    hr = IWMReaderAdvanced4_DeliverTime(Advanced, ~(QWORD)0);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_END_OF_STREAMING, S_OK, (PVOID)2);
    ExpectStatus(WMT_EOF, S_OK, (PVOID)2);
    Tick = GetTickCount() - Tick;
    ok(Tick < 1000, "It took %lu ms\n", Tick);
    ok(g_Samples > 10, "Got %ld samples\n", g_Samples);
    ok(g_LastTime > SECOND, "The last sample is at %I64u\n", g_LastTime);

    hr = IWMReader_Close(Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_CLOSED, S_OK, (PVOID)2);
    g_Advanced = NULL;
    IWMReaderAdvanced4_Release(Advanced);
    IWMReader_Release(Reader);
}

static void Test_NetworkConfig(void)
{
    IWMReaderNetworkConfig2 *Config;
    WMT_PROXY_SETTINGS Settings;
    IWMReader *Reader;
    WCHAR Text[64];
    DWORD Value, Count, i;
    QWORD Time;
    BOOL Flag;
    HRESULT hr;

    hr = WMCreateReader(NULL, WMT_RIGHT_PLAYBACK, &Reader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMReader_QueryInterface(Reader, &IID_IWMReaderNetworkConfig2, (void **)&Config);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    hr = IWMReaderNetworkConfig2_GetBufferingTime(Config, &Time);
    ok(hr == S_OK && Time == 5 * SECOND, "Got hr 0x%lx, time %I64u\n", hr, Time);
    hr = IWMReaderNetworkConfig2_GetProxySettings(Config, L"http", &Settings);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMReaderNetworkConfig2_GetProxySettings(Config, L"bogus", &Settings);
    ok(hr == NS_E_UNKNOWN_PROTOCOL, "Got hr 0x%lx\n", hr);
    hr = IWMReaderNetworkConfig2_GetProxyPort(Config, L"http", &Value);
    ok(hr == S_OK && Value == 80, "Got hr 0x%lx, port %lu\n", hr, Value);
    hr = IWMReaderNetworkConfig2_GetProxyPort(Config, L"rtsp", &Value);
    ok(hr == S_OK && Value == 554, "Got hr 0x%lx, port %lu\n", hr, Value);
    hr = IWMReaderNetworkConfig2_GetEnableHTTP(Config, &Flag);
    ok(SUCCEEDED(hr) && Flag == TRUE, "Got hr 0x%lx, flag %d\n", hr, Flag);
    hr = IWMReaderNetworkConfig2_GetEnableUDP(Config, &Flag);
    ok(SUCCEEDED(hr) && Flag == TRUE, "Got hr 0x%lx, flag %d\n", hr, Flag);
    hr = IWMReaderNetworkConfig2_GetEnableContentCaching(Config, &Flag);
    ok(hr == S_OK && Flag == TRUE, "Got hr 0x%lx, flag %d\n", hr, Flag);
    hr = IWMReaderNetworkConfig2_GetAutoReconnectLimit(Config, &Value);
    ok(SUCCEEDED(hr) && Value == 25, "Got hr 0x%lx, limit %lu\n", hr, Value);
    hr = IWMReaderNetworkConfig2_GetMaxNetPacketSize(Config, &Value);
    ok(hr == S_OK && Value == 65535, "Got hr 0x%lx, size %lu\n", hr, Value);
    hr = IWMReaderNetworkConfig2_GetNumProtocolsSupported(Config, &Count);
    ok(hr == S_OK && Count == 9, "Got hr 0x%lx, %lu protocols\n", hr, Count);
    for (i = 0; i < Count; ++i)
    {
        Value = RTL_NUMBER_OF(Text);
        hr = IWMReaderNetworkConfig2_GetSupportedProtocolName(Config, i, Text, &Value);
        ok(hr == S_OK && Value == lstrlenW(Text) + 1, "Got hr 0x%lx, length %lu\n", hr, Value);
    }
    Value = RTL_NUMBER_OF(Text);
    hr = IWMReaderNetworkConfig2_GetSupportedProtocolName(Config, Count, Text, &Value);
    ok(hr == ASF_E_NOTFOUND, "Got hr 0x%lx\n", hr);
    hr = IWMReaderNetworkConfig2_GetLoggingUrlCount(Config, &Count);
    ok(hr == S_OK && Count == 0, "Got hr 0x%lx, %lu URLs\n", hr, Count);

    /* Windows may store these for the user, so do not change them there */
    if (is_reactos())
    {
        WM_PORT_NUMBER_RANGE Range = { 1000, 2000 };

        hr = IWMReaderNetworkConfig2_SetEnableHTTP(Config, FALSE);
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
        hr = IWMReaderNetworkConfig2_GetEnableHTTP(Config, &Flag);
        ok(hr == S_OK && Flag == FALSE, "Got hr 0x%lx, flag %d\n", hr, Flag);
        hr = IWMReaderNetworkConfig2_SetUDPPortRanges(Config, &Range, 1);
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
        ZeroMemory(&Range, sizeof(Range));
        Count = 1;
        hr = IWMReaderNetworkConfig2_GetUDPPortRanges(Config, &Range, &Count);
        ok(hr == S_OK && Count == 1, "Got hr 0x%lx, %lu ranges\n", hr, Count);
        ok(Range.wPortBegin == 1000 && Range.wPortEnd == 2000, "Got %u-%u\n", Range.wPortBegin, Range.wPortEnd);
        hr = IWMReaderNetworkConfig2_SetProxyHostName(Config, L"http", L"proxy");
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
        Value = RTL_NUMBER_OF(Text);
        hr = IWMReaderNetworkConfig2_GetProxyHostName(Config, L"http", Text, &Value);
        ok(hr == S_OK && Value == 6, "Got hr 0x%lx, length %lu\n", hr, Value);
        ok_wstr(Text, L"proxy");
        hr = IWMReaderNetworkConfig2_AddLoggingUrl(Config, L"http://a/");
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
        hr = IWMReaderNetworkConfig2_AddLoggingUrl(Config, L"http://b/");
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
        Value = RTL_NUMBER_OF(Text);
        hr = IWMReaderNetworkConfig2_GetLoggingUrl(Config, 1, Text, &Value);
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
        ok_wstr(Text, L"http://b/");
        hr = IWMReaderNetworkConfig2_ResetLoggingUrlList(Config);
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
        hr = IWMReaderNetworkConfig2_GetLoggingUrlCount(Config, &Count);
        ok(hr == S_OK && Count == 0, "Got hr 0x%lx, %lu URLs\n", hr, Count);
    }

    IWMReaderNetworkConfig2_Release(Config);
    IWMReader_Release(Reader);
}

static void Test_Editor(void)
{
    WCHAR Text[16];
    WORD Count, Length;
    IWMMetadataEditor *Editor;
    IWMLanguageList *Languages;
    IWMHeaderInfo3 *Header;
    IUnknown *Unknown;
    HRESULT hr;

    hr = WMCreateEditor(&Editor);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IWMMetadataEditor_QueryInterface(Editor, &IID_IWMSyncReader, (void **)&Unknown);
    ok(hr == E_NOINTERFACE, "Got hr 0x%lx\n", hr);
    hr = IWMMetadataEditor_QueryInterface(Editor, &IID_IWMHeaderInfo3, (void **)&Header);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMMetadataEditor_QueryInterface(Editor, &IID_IWMLanguageList, (void **)&Languages);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMMetadataEditor_Close(Editor);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    hr = IWMMetadataEditor_Open(Editor, g_Path);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IWMHeaderInfo3_GetAttributeCount(Header, 0, &Count);
    ok(hr == S_OK && Count >= 21, "Got hr 0x%lx, %u attributes\n", hr, Count);
    ok(GetAttribute((IWMHeaderInfo *)Header, L"FileSize", WMT_TYPE_QWORD, sizeof(QWORD)) == 9636, "Wrong size\n");
    hr = IWMLanguageList_GetLanguageCount(Languages, &Count);
    ok(hr == S_OK && Count == 1, "Got hr 0x%lx, %u languages\n", hr, Count);
    Length = RTL_NUMBER_OF(Text);
    hr = IWMLanguageList_GetLanguageDetails(Languages, 0, Text, &Length);
    ok(hr == S_OK && Length == 6, "Got hr 0x%lx, length %u\n", hr, Length);
    ok_wstr(Text, L"en-us");
    hr = IWMLanguageList_GetLanguageDetails(Languages, 1, Text, &Length);
    ok(FAILED(hr), "Got hr 0x%lx\n", hr);
    hr = IWMMetadataEditor_Close(Editor);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    IWMLanguageList_Release(Languages);
    IWMHeaderInfo3_Release(Header);
    ok(IWMMetadataEditor_Release(Editor) == 0, "The editor is not freed\n");
}

/* The player uses the asynchronous reader, whose buffers come from its advanced callback */
static void Test_UseDuringAllocation(void)
{
    IWMReaderAdvanced *Advanced;
    HRESULT hr;

    hr = WMCreateReader(NULL, WMT_RIGHT_PLAYBACK, &g_AllocReader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IWMReader_QueryInterface(g_AllocReader, &IID_IWMReaderAdvanced, (void **)&Advanced);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    g_Advanced = &g_AdvancedCallback;
    hr = IWMReader_Open(g_AllocReader, g_Path, &g_Callback, (PVOID)1);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_OPENED, S_OK, (PVOID)1);
    hr = IWMReaderAdvanced_SetAllocateForOutput(Advanced, 0, TRUE);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    InterlockedExchange(&g_Samples, 0);
    hr = IWMReader_Start(g_AllocReader, 0, 0, 1.0f, (PVOID)2);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_STARTED, S_OK, (PVOID)2);
    WaitSamples(2);
    ok(g_Allocations >= 2, "Got %ld allocations\n", g_Allocations);

    hr = IWMReader_Stop(g_AllocReader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_STOPPED, S_OK, (PVOID)2);
    hr = IWMReader_Close(g_AllocReader);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ExpectStatus(WMT_CLOSED, S_OK, (PVOID)2);
    g_Advanced = NULL;
    IWMReaderAdvanced_Release(Advanced);
    IWMReader_Release(g_AllocReader);
    g_AllocReader = NULL;
}

START_TEST(Mp3Reader)
{
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    InitializeCriticalSection(&g_Lock);
    g_Event = CreateEventW(NULL, FALSE, FALSE, NULL);

    if (!WriteTestFile(L"wmvtest.mp3", NULL, 0, MAXDWORD))
    {
        skip("Cannot write the test file\n");
        return;
    }
    Test_SyncReader();
    Test_HeaderInfo();
    Test_AsyncReader();
    Test_OutputSettings();
    Test_TryOutputProps();
    Test_StartAtPosition();
    Test_Clocks();
    Test_UserClock();
    Test_UseDuringAllocation();
    Test_NetworkConfig();
    Test_Editor();
    ok(DeleteFileW(g_Path), "The file is still open, error %lu\n", GetLastError());
    Test_OtherFiles();

    CloseHandle(g_Event);
    CoUninitialize();
}
