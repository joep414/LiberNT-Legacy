/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which media type the topology loader selects for a sink that already has a current type
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <mftransform.h>

DEFINE_GUID(PrivateFormat, 0x4d0c5a3e, 0x91f2, 0x4b57, 0xa6, 0x1c, 0x72, 0x0e, 0x35, 0xd8, 0x4b, 0x90);

/* What feeds the sink. */
typedef enum { FROM_STREAM, FROM_TRANSFORM } UPSTREAM;
/* Compared with the current type of the sink, the upstream type ... */
typedef enum { UP_EQUAL, UP_MORE_ATTRIBUTES, UP_FEWER_ATTRIBUTES, UP_OTHER_RATE } UP_TYPE;
/* The types that the sink says it supports. */
typedef enum { ACCEPT_ALL, ACCEPT_CURRENT, ACCEPT_NONE } ACCEPT;

typedef struct
{
    UPSTREAM Upstream;
    UP_TYPE UpType;
    BOOL SinkHasType;
    ACCEPT Accept;
    INT ConnectMethod;
    BOOL Connected;
    /* A converter is put in front of the sink. */
    BOOL Converted;
} OUTPUT_TEST;

static const OUTPUT_TEST *Test;
static IMFMediaType *UpType, *SinkType, *SinkCurrent, *InputType, *OutputType;
static UINT AskedUp, AskedOther;

static HRESULT ReturnType(IMFMediaType *Type, IMFMediaType **Ret, HRESULT Missing)
{
    if (!Type)
        return Missing;
    IMFMediaType_AddRef(*Ret = Type);
    return S_OK;
}

static void ReplaceType(IMFMediaType **Slot, IMFMediaType *Type)
{
    if (Type)
        IMFMediaType_AddRef(Type);
    if (*Slot)
        IMFMediaType_Release(*Slot);
    *Slot = Type;
}

static BOOL IsSameType(IMFMediaType *Type, IMFMediaType *Other)
{
    BOOL Same = FALSE;

    return Type && Other &&
           SUCCEEDED(IMFMediaType_Compare(Type, (IMFAttributes *)Other, MF_ATTRIBUTES_MATCH_ALL_ITEMS, &Same)) && Same;
}

/* All objects are static, so nobody counts references. */
static ULONG WINAPI Static_AddRef(void *Iface) { return 2; }
static ULONG WINAPI Static_Release(void *Iface) { return 1; }

static HRESULT QueryStatic(void *Iface, REFIID riid, const IID *Supported, void **Object)
{
    *Object = IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, Supported) ? Iface : NULL;
    return *Object ? S_OK : E_NOINTERFACE;
}

static HRESULT WINAPI Transform_QueryInterface(IMFTransform *Iface, REFIID riid, void **Object)
{
    return QueryStatic(Iface, riid, &IID_IMFTransform, Object);
}

static HRESULT WINAPI Transform_GetStreamLimits(IMFTransform *Iface, DWORD *InMin, DWORD *InMax, DWORD *OutMin,
                                                DWORD *OutMax)
{
    *InMin = *InMax = *OutMin = *OutMax = 1;
    return S_OK;
}

static HRESULT WINAPI Transform_GetStreamCount(IMFTransform *Iface, DWORD *Inputs, DWORD *Outputs)
{
    *Inputs = *Outputs = 1;
    return S_OK;
}

static HRESULT WINAPI Transform_GetStreamIDs(IMFTransform *Iface, DWORD InputSize, DWORD *Inputs, DWORD OutputSize,
                                             DWORD *Outputs)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Transform_GetInputStreamInfo(IMFTransform *Iface, DWORD Id, MFT_INPUT_STREAM_INFO *Info)
{
    memset(Info, 0, sizeof(*Info));
    return S_OK;
}

static HRESULT WINAPI Transform_GetOutputStreamInfo(IMFTransform *Iface, DWORD Id, MFT_OUTPUT_STREAM_INFO *Info)
{
    memset(Info, 0, sizeof(*Info));
    return S_OK;
}

static HRESULT WINAPI Transform_GetAttributes(IMFTransform *Iface, IMFAttributes **Attributes)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Transform_GetStreamAttributes(IMFTransform *Iface, DWORD Id, IMFAttributes **Attributes)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Transform_DeleteInputStream(IMFTransform *Iface, DWORD Id)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Transform_AddInputStreams(IMFTransform *Iface, DWORD Count, DWORD *Ids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Transform_GetInputAvailableType(IMFTransform *Iface, DWORD Id, DWORD Index, IMFMediaType **Type)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Transform_GetOutputAvailableType(IMFTransform *Iface, DWORD Id, DWORD Index, IMFMediaType **Type)
{
    if (!InputType)
        return MF_E_TRANSFORM_TYPE_NOT_SET;
    return ReturnType(Index ? NULL : UpType, Type, MF_E_NO_MORE_TYPES);
}

static HRESULT WINAPI Transform_SetInputType(IMFTransform *Iface, DWORD Id, IMFMediaType *Type, DWORD Flags)
{
    if (!(Flags & MFT_SET_TYPE_TEST_ONLY))
        ReplaceType(&InputType, Type);
    return S_OK;
}

static HRESULT WINAPI Transform_SetOutputType(IMFTransform *Iface, DWORD Id, IMFMediaType *Type, DWORD Flags)
{
    if (Type && !IsSameType(Type, UpType))
        return MF_E_INVALIDMEDIATYPE;
    if (!(Flags & MFT_SET_TYPE_TEST_ONLY))
        ReplaceType(&OutputType, Type);
    return S_OK;
}

static HRESULT WINAPI Transform_GetInputCurrentType(IMFTransform *Iface, DWORD Id, IMFMediaType **Type)
{
    return ReturnType(InputType, Type, MF_E_TRANSFORM_TYPE_NOT_SET);
}

static HRESULT WINAPI Transform_GetOutputCurrentType(IMFTransform *Iface, DWORD Id, IMFMediaType **Type)
{
    return ReturnType(OutputType, Type, MF_E_TRANSFORM_TYPE_NOT_SET);
}

static HRESULT WINAPI Transform_GetInputStatus(IMFTransform *Iface, DWORD Id, DWORD *Flags)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Transform_GetOutputStatus(IMFTransform *Iface, DWORD *Flags)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Transform_SetOutputBounds(IMFTransform *Iface, LONGLONG Lower, LONGLONG Upper)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Transform_ProcessEvent(IMFTransform *Iface, DWORD Id, IMFMediaEvent *Event)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Transform_ProcessMessage(IMFTransform *Iface, MFT_MESSAGE_TYPE Message, ULONG_PTR Param)
{
    return S_OK;
}

static HRESULT WINAPI Transform_ProcessInput(IMFTransform *Iface, DWORD Id, IMFSample *Sample, DWORD Flags)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Transform_ProcessOutput(IMFTransform *Iface, DWORD Flags, DWORD Count,
                                              MFT_OUTPUT_DATA_BUFFER *Buffers, DWORD *Status)
{
    return E_NOTIMPL;
}

static IMFTransformVtbl TransformVtbl =
{
    Transform_QueryInterface,
    (void *)Static_AddRef,
    (void *)Static_Release,
    Transform_GetStreamLimits,
    Transform_GetStreamCount,
    Transform_GetStreamIDs,
    Transform_GetInputStreamInfo,
    Transform_GetOutputStreamInfo,
    Transform_GetAttributes,
    Transform_GetStreamAttributes,
    Transform_GetStreamAttributes,
    Transform_DeleteInputStream,
    Transform_AddInputStreams,
    Transform_GetInputAvailableType,
    Transform_GetOutputAvailableType,
    Transform_SetInputType,
    Transform_SetOutputType,
    Transform_GetInputCurrentType,
    Transform_GetOutputCurrentType,
    Transform_GetInputStatus,
    Transform_GetOutputStatus,
    Transform_SetOutputBounds,
    Transform_ProcessEvent,
    Transform_ProcessMessage,
    Transform_ProcessInput,
    Transform_ProcessOutput
};
static IMFTransform Transform = { &TransformVtbl };

static HRESULT WINAPI Handler_QueryInterface(IMFMediaTypeHandler *Iface, REFIID riid, void **Object)
{
    return QueryStatic(Iface, riid, &IID_IMFMediaTypeHandler, Object);
}

static HRESULT WINAPI Handler_IsMediaTypeSupported(IMFMediaTypeHandler *Iface, IMFMediaType *Type, IMFMediaType **Closest)
{
    if (Closest)
        *Closest = NULL;
    if (IsSameType(Type, UpType))
        AskedUp++;
    else
        AskedOther++;
    if (Test->Accept == ACCEPT_ALL || (Test->Accept == ACCEPT_CURRENT && IsSameType(Type, SinkType)))
        return S_OK;
    return MF_E_INVALIDMEDIATYPE;
}

static HRESULT WINAPI Handler_GetMediaTypeCount(IMFMediaTypeHandler *Iface, DWORD *Count)
{
    *Count = 0;
    return S_OK;
}

static HRESULT WINAPI Handler_GetMediaTypeByIndex(IMFMediaTypeHandler *Iface, DWORD Index, IMFMediaType **Type)
{
    return MF_E_NO_MORE_TYPES;
}

static HRESULT WINAPI Handler_SetCurrentMediaType(IMFMediaTypeHandler *Iface, IMFMediaType *Type)
{
    ReplaceType(&SinkCurrent, Type);
    return S_OK;
}

static HRESULT WINAPI Handler_GetCurrentMediaType(IMFMediaTypeHandler *Iface, IMFMediaType **Type)
{
    return ReturnType(SinkCurrent, Type, MF_E_NOT_INITIALIZED);
}

static HRESULT WINAPI Handler_GetMajorType(IMFMediaTypeHandler *Iface, GUID *Type)
{
    *Type = MFMediaType_Audio;
    return S_OK;
}

static IMFMediaTypeHandlerVtbl HandlerVtbl =
{
    Handler_QueryInterface,
    (void *)Static_AddRef,
    (void *)Static_Release,
    Handler_IsMediaTypeSupported,
    Handler_GetMediaTypeCount,
    Handler_GetMediaTypeByIndex,
    Handler_SetCurrentMediaType,
    Handler_GetCurrentMediaType,
    Handler_GetMajorType
};
static IMFMediaTypeHandler Handler = { &HandlerVtbl };

static HRESULT WINAPI Sink_QueryInterface(IMFStreamSink *Iface, REFIID riid, void **Object)
{
    return QueryStatic(Iface, riid, &IID_IMFStreamSink, Object);
}

static HRESULT WINAPI Sink_GetEvent(IMFStreamSink *Iface, DWORD Flags, IMFMediaEvent **Event)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Sink_BeginGetEvent(IMFStreamSink *Iface, IMFAsyncCallback *Callback, IUnknown *State)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Sink_EndGetEvent(IMFStreamSink *Iface, IMFAsyncResult *Result, IMFMediaEvent **Event)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Sink_QueueEvent(IMFStreamSink *Iface, MediaEventType Type, REFGUID Extended, HRESULT Status,
                                      const PROPVARIANT *Value)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Sink_GetMediaSink(IMFStreamSink *Iface, IMFMediaSink **Sink)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Sink_GetIdentifier(IMFStreamSink *Iface, DWORD *Id)
{
    *Id = 0;
    return S_OK;
}

static HRESULT WINAPI Sink_GetMediaTypeHandler(IMFStreamSink *Iface, IMFMediaTypeHandler **Ret)
{
    *Ret = &Handler;
    return S_OK;
}

static HRESULT WINAPI Sink_ProcessSample(IMFStreamSink *Iface, IMFSample *Sample)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Sink_PlaceMarker(IMFStreamSink *Iface, MFSTREAMSINK_MARKER_TYPE Type, const PROPVARIANT *Value,
                                       const PROPVARIANT *Context)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Sink_Flush(IMFStreamSink *Iface)
{
    return S_OK;
}

static IMFStreamSinkVtbl SinkVtbl =
{
    Sink_QueryInterface,
    (void *)Static_AddRef,
    (void *)Static_Release,
    Sink_GetEvent,
    Sink_BeginGetEvent,
    Sink_EndGetEvent,
    Sink_QueueEvent,
    Sink_GetMediaSink,
    Sink_GetIdentifier,
    Sink_GetMediaTypeHandler,
    Sink_ProcessSample,
    Sink_PlaceMarker,
    Sink_Flush
};
static IMFStreamSink Sink = { &SinkVtbl };

static IMFMediaType *CreatePcmType(UINT32 Rate)
{
    IMFMediaType *Type = NULL;

    MFCreateMediaType(&Type);
    IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, 2);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Rate);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, Rate * 4);
    IMFMediaType_SetUINT32(Type, &MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
    return Type;
}

static void CreateTypes(void)
{
    if (Test->Upstream == FROM_TRANSFORM)
    {
        MFCreateMediaType(&SinkType);
        IMFMediaType_SetGUID(SinkType, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
        IMFMediaType_SetGUID(SinkType, &MF_MT_SUBTYPE, &PrivateFormat);
        IMFMediaType_SetUINT32(SinkType, &MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
    }
    else
        SinkType = CreatePcmType(44100);

    MFCreateMediaType(&UpType);
    IMFMediaType_CopyAllItems(SinkType, (IMFAttributes *)UpType);
    switch (Test->UpType)
    {
        case UP_EQUAL:
            break;
        case UP_MORE_ATTRIBUTES:
            IMFMediaType_SetUINT32(UpType, &MF_MT_FIXED_SIZE_SAMPLES, TRUE);
            IMFMediaType_SetUINT32(UpType, &MF_MT_SAMPLE_SIZE, 4);
            break;
        case UP_FEWER_ATTRIBUTES:
            IMFMediaType_DeleteItem(UpType, &MF_MT_ALL_SAMPLES_INDEPENDENT);
            break;
        case UP_OTHER_RATE:
            IMFMediaType_SetUINT32(UpType, &MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
            IMFMediaType_SetUINT32(UpType, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 48000 * 4);
            break;
    }
    if (Test->SinkHasType)
        ReplaceType(&SinkCurrent, SinkType);
}

static void ReleaseTypes(void)
{
    ReplaceType(&UpType, NULL);
    ReplaceType(&SinkType, NULL);
    ReplaceType(&SinkCurrent, NULL);
    ReplaceType(&InputType, NULL);
    ReplaceType(&OutputType, NULL);
}

static HRESULT CreateStreamNode(IMFTopologyNode **Node)
{
    IMFMediaType *Type = Test->Upstream == FROM_STREAM ? UpType : CreatePcmType(44100);
    IMFPresentationDescriptor *Presentation;
    IMFMediaTypeHandler *StreamHandler;
    IMFStreamDescriptor *Stream;
    HRESULT hr;

    hr = MFCreateStreamDescriptor(1, 1, &Type, &Stream);
    if (SUCCEEDED(hr))
    {
        IMFStreamDescriptor_GetMediaTypeHandler(Stream, &StreamHandler);
        IMFMediaTypeHandler_SetCurrentMediaType(StreamHandler, Type);
        IMFMediaTypeHandler_Release(StreamHandler);
        hr = MFCreatePresentationDescriptor(1, &Stream, &Presentation);
        if (SUCCEEDED(hr))
        {
            IMFPresentationDescriptor_SelectStream(Presentation, 0);
            hr = MFCreateTopologyNode(MF_TOPOLOGY_SOURCESTREAM_NODE, Node);
            if (SUCCEEDED(hr))
            {
                IMFTopologyNode_SetUnknown(*Node, &MF_TOPONODE_PRESENTATION_DESCRIPTOR, (IUnknown *)Presentation);
                IMFTopologyNode_SetUnknown(*Node, &MF_TOPONODE_STREAM_DESCRIPTOR, (IUnknown *)Stream);
            }
            IMFPresentationDescriptor_Release(Presentation);
        }
        IMFStreamDescriptor_Release(Stream);
    }
    if (Type != UpType)
        IMFMediaType_Release(Type);
    return hr;
}

static void TestOutputNode(const OUTPUT_TEST *Current)
{
    IMFTopologyNode *SourceNode, *TransformNode, *SinkNode;
    IMFTopology *Topology, *Loaded = NULL;
    IMFTopoLoader *Loader;
    WORD Count = 0;
    HRESULT hr;

    Test = Current;
    AskedUp = AskedOther = 0;
    CreateTypes();

    hr = CreateStreamNode(&SourceNode);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
    {
        ReleaseTypes();
        return;
    }
    MFCreateTopology(&Topology);
    MFCreateTopologyNode(MF_TOPOLOGY_OUTPUT_NODE, &SinkNode);
    IMFTopologyNode_SetObject(SinkNode, (IUnknown *)&Sink);
    if (Test->ConnectMethod >= 0)
        IMFTopologyNode_SetUINT32(SinkNode, &MF_TOPONODE_CONNECT_METHOD, Test->ConnectMethod);
    IMFTopology_AddNode(Topology, SourceNode);
    IMFTopology_AddNode(Topology, SinkNode);
    if (Test->Upstream == FROM_TRANSFORM)
    {
        MFCreateTopologyNode(MF_TOPOLOGY_TRANSFORM_NODE, &TransformNode);
        IMFTopologyNode_SetObject(TransformNode, (IUnknown *)&Transform);
        IMFTopology_AddNode(Topology, TransformNode);
        IMFTopologyNode_ConnectOutput(SourceNode, 0, TransformNode, 0);
        IMFTopologyNode_ConnectOutput(TransformNode, 0, SinkNode, 0);
        IMFTopologyNode_Release(TransformNode);
    }
    else
        IMFTopologyNode_ConnectOutput(SourceNode, 0, SinkNode, 0);

    hr = MFCreateTopoLoader(&Loader);
    ok_hex(hr, S_OK);
    hr = IMFTopoLoader_Load(Loader, Topology, &Loaded, NULL);
    ok(Test->Connected ? hr == S_OK : FAILED(hr), "Got %#lx\n", hr);
    ok(AskedUp, "The sink was not asked about the upstream type, but %u times about others\n", AskedOther);
    if (SUCCEEDED(hr) && Loaded)
    {
        hr = IMFTopology_GetNodeCount(Loaded, &Count);
        ok_hex(hr, S_OK);
        ok_int(Count, 2 + (Test->Upstream == FROM_TRANSFORM) + Test->Converted);
        if (Test->Upstream == FROM_TRANSFORM)
            ok(IsSameType(OutputType, UpType), "The transform has another output type\n");
        /* The loader leaves the sink alone, the session gives it the type later. */
        ok(SinkCurrent == (Test->SinkHasType ? SinkType : NULL), "The current type of the sink changed\n");
    }

    if (Loaded)
        IMFTopology_Release(Loaded);
    IMFTopoLoader_Release(Loader);
    IMFTopology_Clear(Topology);
    IMFTopology_Release(Topology);
    IMFTopologyNode_Release(SourceNode);
    IMFTopologyNode_Release(SinkNode);
    ReleaseTypes();
}

START_TEST(OutputNodeType)
{
    static const INT Methods[] = { -1, MF_CONNECT_DIRECT, MF_CONNECT_ALLOW_CONVERTER, MF_CONNECT_ALLOW_DECODER };
    OUTPUT_TEST Case;
    HRESULT hr;
    UINT Index;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    ok_hex(hr, S_OK);

    for (Index = 0; Index < 2 * 4 * 2 * 3 * ARRAYSIZE(Methods); Index++)
    {
        Case.Upstream = Index / 96;
        Case.UpType = Index / 24 % 4;
        Case.SinkHasType = Index / 12 % 2;
        Case.Accept = Index / 4 % 3;
        Case.ConnectMethod = Methods[Index % 4];
        /* Without a type of the sink it depends on the attributes that a converter lists. */
        if (Case.Upstream == FROM_STREAM && Case.UpType == UP_FEWER_ATTRIBUTES && !Case.SinkHasType &&
            Case.Accept == ACCEPT_CURRENT && Case.ConnectMethod != MF_CONNECT_DIRECT)
            continue;
        /* The answer of the sink counts. Its current type only says what a converter has to deliver. */
        Case.Connected = Case.Accept == ACCEPT_ALL || (Case.Accept == ACCEPT_CURRENT && Case.UpType == UP_EQUAL);
        Case.Converted = !Case.Connected && Case.Upstream == FROM_STREAM && Case.UpType >= UP_FEWER_ATTRIBUTES &&
                         Case.SinkHasType && Case.Accept == ACCEPT_CURRENT && Case.ConnectMethod != MF_CONNECT_DIRECT;
        Case.Connected |= Case.Converted;
        winetest_push_context("upstream %d, type %d, current %d, accept %d, method %d", Case.Upstream, Case.UpType,
                              Case.SinkHasType, Case.Accept, Case.ConnectMethod);
        TestOutputNode(&Case);
        winetest_pop_context();
    }

    MFShutdown();
    CoUninitialize();
}
