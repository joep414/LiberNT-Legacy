/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test tee nodes and optional branches in the topology loader and the media session
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <mftransform.h>

#define WAVE_RATE 44100
#define WAVE_SIZE (WAVE_RATE * 4)

typedef enum { TYPE_SAME, TYPE_FLOAT_48000, TYPE_VIDEO } BRANCH_TYPE;

/* What the node of a resampler holds. */
typedef enum { OBJECT_TRANSFORM, OBJECT_ACTIVATE, OBJECT_CLASS_ID, OBJECT_UNKNOWN_CLASS_ID, OBJECT_FAILING_ACTIVATE } NODE_OBJECT;

typedef struct
{
    const char *Name;
    BOOL OptionalTee;
    INT BranchMethod;
    BRANCH_TYPE BranchType;
    /* The branch is connected to the first output of the tee node. */
    BOOL BranchFirst;
    /* A resampler in front of the tee node, and one in the branch. */
    BOOL Resampler;
    BOOL BranchResampler;
    /* This sink plays in real time, the other one takes samples as fast as it gets them. */
    INT ClockedSink;
    INT DiscardableOutput;

    HRESULT LoadResult;
    WORD NodeCount;
    BOOL BranchLeftOut;
    UINT32 TeeRate;

    NODE_OBJECT ResamplerObject;
    NODE_OBJECT BranchResamplerObject;
} TEE_TEST;

typedef struct
{
    IMFSampleGrabberSinkCallback Iface;
    LONG Samples;
    LONG Bytes;
    LONGLONG LastTime;
    BOOL WrongOrder;
    DWORD LastTick;
} GRABBER;

static const GUID NoFormat;
static WCHAR WaveFile[MAX_PATH];

static HRESULT WINAPI Grabber_QueryInterface(IMFSampleGrabberSinkCallback *Iface, REFIID riid, void **Object)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IMFClockStateSink) ||
        IsEqualIID(riid, &IID_IMFSampleGrabberSinkCallback))
    {
        *Object = Iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Grabber_AddRef(IMFSampleGrabberSinkCallback *Iface)
{
    return 2;
}

static ULONG WINAPI Grabber_Release(IMFSampleGrabberSinkCallback *Iface)
{
    return 1;
}

static HRESULT WINAPI Grabber_OnClockStart(IMFSampleGrabberSinkCallback *Iface, MFTIME Time, LONGLONG Offset)
{
    return S_OK;
}

static HRESULT WINAPI Grabber_OnClockChange(IMFSampleGrabberSinkCallback *Iface, MFTIME Time)
{
    return S_OK;
}

static HRESULT WINAPI Grabber_OnClockSetRate(IMFSampleGrabberSinkCallback *Iface, MFTIME Time, float Rate)
{
    return S_OK;
}

static HRESULT WINAPI Grabber_OnSetPresentationClock(IMFSampleGrabberSinkCallback *Iface, IMFPresentationClock *Clock)
{
    return S_OK;
}

static HRESULT WINAPI Grabber_OnProcessSample(IMFSampleGrabberSinkCallback *Iface, REFGUID MajorType, DWORD Flags,
                                              LONGLONG Time, LONGLONG Duration, const BYTE *Buffer, DWORD Size)
{
    GRABBER *Grabber = CONTAINING_RECORD(Iface, GRABBER, Iface);

    if (Grabber->Samples && Time <= Grabber->LastTime)
        Grabber->WrongOrder = TRUE;
    Grabber->LastTime = Time;
    Grabber->LastTick = GetTickCount();
    Grabber->Bytes += Size;
    Grabber->Samples++;
    return S_OK;
}

static HRESULT WINAPI Grabber_OnShutdown(IMFSampleGrabberSinkCallback *Iface)
{
    return S_OK;
}

static IMFSampleGrabberSinkCallbackVtbl GrabberVtbl =
{
    Grabber_QueryInterface,
    Grabber_AddRef,
    Grabber_Release,
    Grabber_OnClockStart,
    Grabber_OnClockChange,
    Grabber_OnClockChange,
    Grabber_OnClockChange,
    Grabber_OnClockSetRate,
    Grabber_OnSetPresentationClock,
    Grabber_OnProcessSample,
    Grabber_OnShutdown,
};

static BOOL CreateWaveFile(void)
{
    static const WAVEFORMATEX Format = { WAVE_FORMAT_PCM, 2, WAVE_RATE, WAVE_RATE * 4, 4, 16, 0 };
    DWORD Header[5] = { 0x46464952, 36 + WAVE_SIZE, 0x45564157, 0x20746d66, 16 };
    DWORD Data[2] = { 0x61746164, WAVE_SIZE }, Written;
    WCHAR Path[MAX_PATH];
    HANDLE File;
    BYTE *Samples;
    BOOL Ret;

    GetTempPathW(ARRAYSIZE(Path), Path);
    swprintf(WaveFile, ARRAYSIZE(WaveFile), L"%stee%lu.wav", Path, GetCurrentProcessId());
    File = CreateFileW(WaveFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Samples = calloc(1, WAVE_SIZE);
    Ret = Samples && WriteFile(File, Header, sizeof(Header), &Written, NULL) &&
          WriteFile(File, &Format, 16, &Written, NULL) && WriteFile(File, Data, sizeof(Data), &Written, NULL) &&
          WriteFile(File, Samples, WAVE_SIZE, &Written, NULL);
    free(Samples);
    CloseHandle(File);
    return Ret;
}

static IMFMediaType *CreateType(BRANCH_TYPE Type)
{
    UINT32 Rate = Type == TYPE_SAME ? WAVE_RATE : 48000, Bits = Type == TYPE_SAME ? 16 : 32;
    IMFMediaType *MediaType;

    MFCreateMediaType(&MediaType);
    if (Type == TYPE_VIDEO)
    {
        IMFMediaType_SetGUID(MediaType, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
        IMFMediaType_SetGUID(MediaType, &MF_MT_SUBTYPE, &MFVideoFormat_RGB32);
        return MediaType;
    }
    IMFMediaType_SetGUID(MediaType, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(MediaType, &MF_MT_SUBTYPE, Type == TYPE_SAME ? &MFAudioFormat_PCM : &MFAudioFormat_Float);
    IMFMediaType_SetUINT32(MediaType, &MF_MT_AUDIO_NUM_CHANNELS, 2);
    IMFMediaType_SetUINT32(MediaType, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Rate);
    IMFMediaType_SetUINT32(MediaType, &MF_MT_AUDIO_BITS_PER_SAMPLE, Bits);
    IMFMediaType_SetUINT32(MediaType, &MF_MT_AUDIO_BLOCK_ALIGNMENT, Bits / 4);
    IMFMediaType_SetUINT32(MediaType, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, Rate * Bits / 4);
    return MediaType;
}

static HRESULT CreateSourceNode(IMFMediaSource **Source, IMFTopologyNode **Node)
{
    IMFPresentationDescriptor *Presentation;
    IMFStreamDescriptor *Stream;
    IMFSourceResolver *Resolver;
    MF_OBJECT_TYPE Type;
    IUnknown *Object;
    BOOL Selected;
    HRESULT hr;

    *Source = NULL;
    if (FAILED(hr = MFCreateSourceResolver(&Resolver)))
        return hr;
    hr = IMFSourceResolver_CreateObjectFromURL(Resolver, WaveFile, MF_RESOLUTION_MEDIASOURCE, NULL, &Type, &Object);
    IMFSourceResolver_Release(Resolver);
    if (FAILED(hr))
        return hr;
    hr = IUnknown_QueryInterface(Object, &IID_IMFMediaSource, (void **)Source);
    IUnknown_Release(Object);
    if (FAILED(hr) || FAILED(hr = IMFMediaSource_CreatePresentationDescriptor(*Source, &Presentation)))
        return hr;
    hr = IMFPresentationDescriptor_GetStreamDescriptorByIndex(Presentation, 0, &Selected, &Stream);
    if (SUCCEEDED(hr))
        hr = MFCreateTopologyNode(MF_TOPOLOGY_SOURCESTREAM_NODE, Node);
    if (SUCCEEDED(hr))
    {
        IMFTopologyNode_SetUnknown(*Node, &MF_TOPONODE_SOURCE, (IUnknown *)*Source);
        IMFTopologyNode_SetUnknown(*Node, &MF_TOPONODE_PRESENTATION_DESCRIPTOR, (IUnknown *)Presentation);
        IMFTopologyNode_SetUnknown(*Node, &MF_TOPONODE_STREAM_DESCRIPTOR, (IUnknown *)Stream);
        IMFStreamDescriptor_Release(Stream);
    }
    IMFPresentationDescriptor_Release(Presentation);
    return hr;
}

static HRESULT CreateSinkNode(GRABBER *Grabber, BRANCH_TYPE Type, BOOL Clocked, IMFActivate **Activate,
                              IMFTopologyNode **Node)
{
    IMFMediaType *MediaType = CreateType(Type);
    IMFStreamSink *Stream;
    IMFMediaSink *Sink;
    HRESULT hr;

    Grabber->Iface.lpVtbl = &GrabberVtbl;
    hr = MFCreateSampleGrabberSinkActivate(MediaType, &Grabber->Iface, Activate);
    IMFMediaType_Release(MediaType);
    if (FAILED(hr))
        return hr;
    if (!Clocked)
        IMFActivate_SetUINT32(*Activate, &MF_SAMPLEGRABBERSINK_IGNORE_CLOCK, TRUE);
    if (FAILED(hr = IMFActivate_ActivateObject(*Activate, &IID_IMFMediaSink, (void **)&Sink)))
        return hr;
    hr = IMFMediaSink_GetStreamSinkByIndex(Sink, 0, &Stream);
    IMFMediaSink_Release(Sink);
    if (SUCCEEDED(hr))
    {
        hr = MFCreateTopologyNode(MF_TOPOLOGY_OUTPUT_NODE, Node);
        if (SUCCEEDED(hr))
            IMFTopologyNode_SetObject(*Node, (IUnknown *)Stream);
        IMFStreamSink_Release(Stream);
    }
    return hr;
}

static HRESULT CreateResamplerActivate(const CLSID *Class, IMFActivate **Activate)
{
    IMFActivate **List = NULL;
    UINT32 i, Count = 0;
    HRESULT hr;
    GUID Id;

    *Activate = NULL;
    hr = MFTEnumEx(MFT_CATEGORY_AUDIO_EFFECT, MFT_ENUM_FLAG_ALL, NULL, NULL, &List, &Count);
    if (FAILED(hr))
        return hr;
    for (i = 0; i < Count; i++)
    {
        if (!*Activate && SUCCEEDED(IMFActivate_GetGUID(List[i], &MFT_TRANSFORM_CLSID_Attribute, &Id)) && IsEqualGUID(&Id, Class))
            *Activate = List[i];
        else
            IMFActivate_Release(List[i]);
    }
    CoTaskMemFree(List);
    return *Activate ? S_OK : MF_E_NOT_FOUND;
}

static HRESULT CreateResamplerNode(NODE_OBJECT Object, IMFTopologyNode **Node)
{
    static const CLSID Resampler = { 0xf447b69e, 0x1884, 0x4a7e, { 0x80, 0x55, 0x34, 0x6f, 0x74, 0xd6, 0xed, 0xb3 } };
    static const CLSID Unknown = { 0xf447b69e, 0x1884, 0x4a7e, { 0x80, 0x55, 0x34, 0x6f, 0x74, 0xd6, 0xed, 0x00 } };
    IUnknown *Holder = NULL;
    HRESULT hr;

    hr = MFCreateTopologyNode(MF_TOPOLOGY_TRANSFORM_NODE, Node);
    if (FAILED(hr))
        return hr;

    if (Object == OBJECT_TRANSFORM)
        hr = CoCreateInstance(&Resampler, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (void **)&Holder);
    else if (Object == OBJECT_ACTIVATE)
        hr = CreateResamplerActivate(&Resampler, (IMFActivate **)&Holder);
    else if (Object == OBJECT_FAILING_ACTIVATE)
        hr = MFCreateTransformActivate((IMFActivate **)&Holder);
    else
        hr = IMFTopologyNode_SetGUID(*Node, &MF_TOPONODE_TRANSFORM_OBJECTID, Object == OBJECT_CLASS_ID ? &Resampler : &Unknown);

    if (Holder)
    {
        hr = IMFTopologyNode_SetObject(*Node, Holder);
        IUnknown_Release(Holder);
    }
    return hr;
}

static BOOL WaitForEvent(IMFMediaSession *Session, MediaEventType Expected)
{
    DWORD Start = GetTickCount();
    MediaEventType Type;
    IMFMediaEvent *Event;
    HRESULT hr, Status;

    while (GetTickCount() - Start < 10000)
    {
        hr = IMFMediaSession_GetEvent(Session, MF_EVENT_FLAG_NO_WAIT, &Event);
        if (hr == MF_E_NO_EVENTS_AVAILABLE)
        {
            Sleep(5);
            continue;
        }
        if (FAILED(hr))
            break;
        IMFMediaEvent_GetType(Event, &Type);
        IMFMediaEvent_GetStatus(Event, &Status);
        IMFMediaEvent_Release(Event);
        ok(Status == S_OK, "event %lu: status 0x%lx\n", Type, Status);
        if (Type == Expected)
            return TRUE;
        if (Type == MEError)
            break;
    }
    return FALSE;
}

static void CheckAmount(const GRABBER *Grabber, BRANCH_TYPE Type, BOOL Exact, UINT Percent)
{
    LONG Expected = (Type == TYPE_SAME ? WAVE_SIZE : 48000 * 8) / 100 * Percent;

    /* Converters may keep a few samples to themselves. */
    if (Exact)
        ok(Grabber->Bytes == Expected, "got %ld bytes, expected %ld\n", Grabber->Bytes, Expected);
    else
        ok(abs(Grabber->Bytes - Expected) < Expected / 20, "got %ld bytes, expected about %ld\n", Grabber->Bytes, Expected);
    ok(!Grabber->WrongOrder, "samples out of order\n");
}

static void PlayTopology(const TEE_TEST *Test, IMFTopology *Topology, GRABBER *Grabbers)
{
    BOOL Exact = Test->BranchType == TYPE_SAME && !Test->Resampler && !Test->BranchResampler;
    IMFMediaSession *Session;
    PROPVARIANT Position;
    HRESULT hr;
    UINT i;

    hr = MFCreateMediaSession(NULL, &Session);
    ok(hr == S_OK, "MFCreateMediaSession: 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IMFMediaSession_SetTopology(Session, 0, Topology);
    ok(hr == S_OK, "SetTopology: 0x%lx\n", hr);

    /* The second round starts in the middle, after the presentation has ended. */
    for (i = 0; i < 2; i++)
    {
        winetest_push_context("round %u", i);
        Grabbers[0].Bytes = Grabbers[0].Samples = Grabbers[1].Bytes = Grabbers[1].Samples = 0;
        Position.vt = VT_I8;
        Position.hVal.QuadPart = i * 5000000;
        hr = IMFMediaSession_Start(Session, &NoFormat, &Position);
        ok(hr == S_OK, "Start: 0x%lx\n", hr);
        ok(WaitForEvent(Session, MESessionEnded), "the presentation did not end\n");

        winetest_push_context("main sink");
        CheckAmount(&Grabbers[0], TYPE_SAME, Exact, i ? 50 : 100);
        winetest_pop_context();
        winetest_push_context("branch sink");
        if (Test->BranchLeftOut)
        {
            ok(!Grabbers[1].Samples, "got %ld samples\n", Grabbers[1].Samples);
        }
        else if (Test->DiscardableOutput == Test->ClockedSink && Test->ClockedSink == 1)
        {
            ok(Grabbers[1].Samples > 0, "got no samples\n");
            if (!i)
                ok(Grabbers[1].Bytes < Grabbers[0].Bytes, "got all %ld bytes\n", Grabbers[1].Bytes);
        }
        else
        {
            CheckAmount(&Grabbers[1], Test->BranchType, Exact, i ? 50 : 100);
        }
        winetest_pop_context();
        winetest_pop_context();
    }

    /* Without samples to discard, no sink waits for the other one. */
    if (Test->ClockedSink >= 0 && Test->DiscardableOutput < 0)
        ok(Grabbers[Test->ClockedSink].LastTick - Grabbers[!Test->ClockedSink].LastTick >= 200, "sinks took %ld ms\n",
           (LONG)(Grabbers[Test->ClockedSink].LastTick - Grabbers[!Test->ClockedSink].LastTick));

    IMFMediaSession_Close(Session);
    ok(WaitForEvent(Session, MESessionClosed), "the session did not close\n");
    IMFMediaSession_Shutdown(Session);
    IMFMediaSession_Release(Session);
}

static void CheckResolved(const TEE_TEST *Test, IMFTopology *Resolved, IMFTopologyNode *Tee, IMFTopologyNode *BranchSink)
{
    IMFTopologyNode *Node, *Down;
    UINT32 Value = 0xdeadbeef;
    IMFMediaType *Type;
    WORD Count = 0;
    DWORD Input;
    TOPOID Id;
    HRESULT hr;
    UINT i;

    IMFTopology_GetNodeCount(Resolved, &Count);
    ok(Count == Test->NodeCount, "got %u nodes, expected %u\n", Count, Test->NodeCount);
    IMFTopology_GetUINT32(Resolved, &MF_TOPOLOGY_RESOLUTION_STATUS, &Value);
    ok(Value == MF_TOPOLOGY_RESOLUTION_SUCCEEDED, "resolution status %u\n", Value);

    IMFTopologyNode_GetTopoNodeID(BranchSink, &Id);
    hr = IMFTopology_GetNodeByID(Resolved, Id, &Node);
    ok(SUCCEEDED(hr) == !Test->BranchLeftOut, "sink of the branch: 0x%lx\n", hr);
    if (SUCCEEDED(hr))
        IMFTopologyNode_Release(Node);

    IMFTopologyNode_GetTopoNodeID(Tee, &Id);
    hr = IMFTopology_GetNodeByID(Resolved, Id, &Node);
    ok(hr == S_OK, "no tee node: 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    for (i = 0; i < 2; i++)
    {
        hr = IMFTopologyNode_GetOutput(Node, i, &Down, &Input);
        ok(SUCCEEDED(hr) == (i == 0 || !Test->BranchLeftOut), "output %u: 0x%lx\n", i, hr);
        if (FAILED(hr))
            continue;
        IMFTopologyNode_Release(Down);
        Value = 0;
        hr = MFGetTopoNodeCurrentType(Node, i, TRUE, &Type);
        ok(hr == S_OK, "type of output %u: 0x%lx\n", i, hr);
        if (FAILED(hr))
            continue;
        IMFMediaType_GetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &Value);
        ok(Value == Test->TeeRate, "output %u: rate %u, expected %u\n", i, Value, Test->TeeRate);
        IMFMediaType_Release(Type);
    }
    IMFTopologyNode_Release(Node);
}

static void TestTee(const TEE_TEST *Test)
{
    enum { SOURCE, TEE, MAIN_SINK, BRANCH_SINK, RESAMPLER, BRANCH_RESAMPLER, NODE_COUNT };
    IMFTopologyNode *Nodes[NODE_COUNT] = { NULL }, *Last;
    IMFTopology *Topology, *Resolved = NULL;
    IMFActivate *Activates[2] = { NULL };
    IMFMediaSource *Source = NULL;
    GRABBER Grabbers[2] = { 0 };
    IMFTopoLoader *Loader;
    UINT32 Discardable = Test->DiscardableOutput;
    HRESULT hr;
    UINT i;

    winetest_push_context("%s", Test->Name);

    hr = CreateSourceNode(&Source, &Nodes[SOURCE]);
    ok(hr == S_OK, "source: 0x%lx\n", hr);
    if (SUCCEEDED(hr))
        hr = MFCreateTopologyNode(MF_TOPOLOGY_TEE_NODE, &Nodes[TEE]);
    if (SUCCEEDED(hr))
        hr = CreateSinkNode(&Grabbers[0], TYPE_SAME, Test->ClockedSink == 0, &Activates[0], &Nodes[MAIN_SINK]);
    if (SUCCEEDED(hr))
        hr = CreateSinkNode(&Grabbers[1], Test->BranchType, Test->ClockedSink == 1, &Activates[1], &Nodes[BRANCH_SINK]);
    if (SUCCEEDED(hr) && Test->Resampler)
        hr = CreateResamplerNode(Test->ResamplerObject, &Nodes[RESAMPLER]);
    if (SUCCEEDED(hr) && Test->BranchResampler)
        hr = CreateResamplerNode(Test->BranchResamplerObject, &Nodes[BRANCH_RESAMPLER]);
    ok(hr == S_OK, "nodes: 0x%lx\n", hr);
    if (FAILED(hr))
        goto Done;

    if (Test->OptionalTee)
        IMFTopologyNode_SetUINT32(Nodes[TEE], &MF_TOPONODE_CONNECT_METHOD, MF_CONNECT_AS_OPTIONAL);
    if (Test->DiscardableOutput >= 0)
        IMFTopologyNode_SetBlob(Nodes[TEE], &MF_TOPONODE_DISCARDABLE, (const UINT8 *)&Discardable, sizeof(Discardable));
    if (Test->BranchMethod >= 0)
    {
        IMFTopologyNode_SetUINT32(Nodes[BRANCH_SINK], &MF_TOPONODE_CONNECT_METHOD, Test->BranchMethod);
        if (Test->BranchResampler)
            IMFTopologyNode_SetUINT32(Nodes[BRANCH_RESAMPLER], &MF_TOPONODE_CONNECT_METHOD, Test->BranchMethod | MF_CONNECT_ALLOW_CONVERTER);
    }

    MFCreateTopology(&Topology);
    for (i = 0; i < NODE_COUNT; i++)
    {
        if (Nodes[i])
            IMFTopology_AddNode(Topology, Nodes[i]);
    }
    Last = Nodes[SOURCE];
    if (Test->Resampler)
    {
        IMFTopologyNode_ConnectOutput(Last, 0, Nodes[RESAMPLER], 0);
        Last = Nodes[RESAMPLER];
    }
    IMFTopologyNode_ConnectOutput(Last, 0, Nodes[TEE], 0);
    IMFTopologyNode_ConnectOutput(Nodes[TEE], Test->BranchFirst, Nodes[MAIN_SINK], 0);
    if (Test->BranchResampler)
    {
        IMFTopologyNode_ConnectOutput(Nodes[TEE], !Test->BranchFirst, Nodes[BRANCH_RESAMPLER], 0);
        IMFTopologyNode_ConnectOutput(Nodes[BRANCH_RESAMPLER], 0, Nodes[BRANCH_SINK], 0);
    }
    else
    {
        IMFTopologyNode_ConnectOutput(Nodes[TEE], !Test->BranchFirst, Nodes[BRANCH_SINK], 0);
    }

    MFCreateTopoLoader(&Loader);
    hr = IMFTopoLoader_Load(Loader, Topology, &Resolved, NULL);
    ok(hr == Test->LoadResult, "Load: 0x%lx, expected 0x%lx\n", hr, Test->LoadResult);
    IMFTopoLoader_Release(Loader);
    if (SUCCEEDED(hr) && SUCCEEDED(Test->LoadResult))
    {
        CheckResolved(Test, Resolved, Nodes[TEE], Nodes[BRANCH_SINK]);
        PlayTopology(Test, Topology, Grabbers);
    }
    if (SUCCEEDED(hr))
        IMFTopology_Release(Resolved);
    IMFTopology_Release(Topology);

Done:
    for (i = 0; i < NODE_COUNT; i++)
    {
        if (Nodes[i])
            IMFTopologyNode_Release(Nodes[i]);
    }
    for (i = 0; i < ARRAYSIZE(Activates); i++)
    {
        if (Activates[i])
        {
            IMFActivate_ShutdownObject(Activates[i]);
            IMFActivate_Release(Activates[i]);
        }
    }
    if (Source)
    {
        IMFMediaSource_Shutdown(Source);
        IMFMediaSource_Release(Source);
    }
    winetest_pop_context();
}

START_TEST(TeeNode)
{
    static const TEE_TEST Tests[] =
    {
        { "plain", FALSE, -1, TYPE_SAME, FALSE, FALSE, FALSE, -1, -1, S_OK, 4, FALSE, 44100 },
        { "converted branch", FALSE, -1, TYPE_FLOAT_48000, FALSE, FALSE, FALSE, -1, -1, S_OK, 5, FALSE, 44100 },
        { "converted first branch", FALSE, -1, TYPE_FLOAT_48000, TRUE, FALSE, FALSE, -1, -1, S_OK, 5, FALSE, 44100 },
        { "failing branch", FALSE, -1, TYPE_VIDEO, FALSE, FALSE, FALSE, -1, -1, MF_E_TOPO_CODEC_NOT_FOUND },
        { "failing optional branch", FALSE, MF_CONNECT_AS_OPTIONAL_BRANCH, TYPE_VIDEO, FALSE, FALSE, FALSE, -1, -1, S_OK, 3, TRUE, 44100 },
        { "optional branch without converter", TRUE, MF_CONNECT_AS_OPTIONAL_BRANCH, TYPE_FLOAT_48000, FALSE, FALSE, FALSE, -1, -1, S_OK, 3, TRUE, 44100 },
        { "optional branch with converter", TRUE, MF_CONNECT_AS_OPTIONAL_BRANCH | MF_CONNECT_ALLOW_CONVERTER, TYPE_FLOAT_48000, FALSE, FALSE, FALSE, -1, -1, S_OK, 5, FALSE, 44100 },
        { "optional tee", TRUE, MF_CONNECT_AS_OPTIONAL_BRANCH, TYPE_SAME, FALSE, FALSE, FALSE, -1, -1, S_OK, 4, FALSE, 44100 },
        { "optional tee, failing branch", TRUE, -1, TYPE_VIDEO, FALSE, FALSE, FALSE, -1, -1, MF_E_TOPO_CODEC_NOT_FOUND },
        { "optional tee, converted first branch", TRUE, -1, TYPE_FLOAT_48000, TRUE, FALSE, FALSE, -1, -1, S_OK, 6, FALSE, 48000 },
        { "failing optional branch with transform", TRUE, MF_CONNECT_AS_OPTIONAL_BRANCH, TYPE_VIDEO, FALSE, FALSE, TRUE, -1, -1, S_OK, 3, TRUE, 44100 },
        { "optional branch with transform", TRUE, MF_CONNECT_AS_OPTIONAL_BRANCH, TYPE_FLOAT_48000, FALSE, TRUE, TRUE, -1, 1, S_OK, 7, FALSE, 44100 },
        { "activation objects", TRUE, MF_CONNECT_AS_OPTIONAL_BRANCH, TYPE_FLOAT_48000, FALSE, TRUE, TRUE, -1, 1, S_OK, 7, FALSE, 44100, OBJECT_ACTIVATE, OBJECT_ACTIVATE },
        { "class ids", TRUE, MF_CONNECT_AS_OPTIONAL_BRANCH, TYPE_FLOAT_48000, FALSE, TRUE, TRUE, -1, 1, S_OK, 7, FALSE, 44100, OBJECT_CLASS_ID, OBJECT_CLASS_ID },
        { "unknown class id", FALSE, -1, TYPE_SAME, FALSE, FALSE, TRUE, -1, -1, MF_E_TOPO_CODEC_NOT_FOUND, 0, FALSE, 0, OBJECT_TRANSFORM, OBJECT_UNKNOWN_CLASS_ID },
        { "unknown class id in optional branch", TRUE, MF_CONNECT_AS_OPTIONAL_BRANCH, TYPE_SAME, FALSE, FALSE, TRUE, -1, -1, S_OK, 3, TRUE, 44100, OBJECT_TRANSFORM, OBJECT_UNKNOWN_CLASS_ID },
        { "failing activation object", FALSE, -1, TYPE_SAME, FALSE, FALSE, TRUE, -1, -1, MF_E_TOPO_CODEC_NOT_FOUND, 0, FALSE, 0, OBJECT_TRANSFORM, OBJECT_FAILING_ACTIVATE },
        { "failing activation object in optional branch", TRUE, MF_CONNECT_AS_OPTIONAL_BRANCH, TYPE_SAME, FALSE, FALSE, TRUE, -1, -1, S_OK, 3, TRUE, 44100, OBJECT_TRANSFORM, OBJECT_FAILING_ACTIVATE },
        { "slow branch", FALSE, -1, TYPE_SAME, FALSE, FALSE, FALSE, 1, -1, S_OK, 4, FALSE, 44100 },
        { "slow main sink", FALSE, -1, TYPE_SAME, FALSE, FALSE, FALSE, 0, -1, S_OK, 4, FALSE, 44100 },
        { "slow discardable branch", FALSE, -1, TYPE_SAME, FALSE, FALSE, FALSE, 1, 1, S_OK, 4, FALSE, 44100 },
        { "slow main sink, discardable branch", FALSE, -1, TYPE_SAME, FALSE, FALSE, FALSE, 0, 1, S_OK, 4, FALSE, 44100 },
    };
    UINT i;

    /* The session releases the transforms on another thread, maybe after COM would have unloaded their DLL. */
    LoadLibraryW(L"resampledmo.dll");
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(MFStartup(MF_VERSION, MFSTARTUP_FULL) == S_OK, "MFStartup failed\n");
    if (CreateWaveFile())
    {
        for (i = 0; i < ARRAYSIZE(Tests); i++)
            TestTee(&Tests[i]);
    }
    else
    {
        skip("cannot create %ls\n", WaveFile);
    }
    DeleteFileW(WaveFile);
    MFShutdown();
    CoUninitialize();
}
