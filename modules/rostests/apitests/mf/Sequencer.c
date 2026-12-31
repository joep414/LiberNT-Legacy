/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Playing several topologies in turn through the sequencer source
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>

DEFINE_GUID(TIME_FORMAT_SEGMENT_OFFSET, 0xc8b8be77, 0x869c, 0x431d, 0x81, 0x2e, 0x16, 0x96, 0x93, 0xf6, 0x5a, 0x39);

#define SEGMENTS    3
#define SAMPLE_RATE 22050
#define BLOCK_ALIGN 4
#define MILLISECOND 10000

/* The length of each file, all different */
static const DWORD Lengths[SEGMENTS] = { 600, 400, 500 };

typedef struct _SEGMENT
{
    IMFSampleGrabberSinkCallback Callback;
    WCHAR Path[MAX_PATH];
    IMFMediaSource *Source;
    IMFTopology *Topology;
    MFSequencerElementId Id;
    LONGLONG FirstTime;
    DWORD Bytes;
    LONG Order;
} SEGMENT;

static SEGMENT Segments[SEGMENTS];
static LONG Order;

static HRESULT WINAPI Grabber_QueryInterface(IMFSampleGrabberSinkCallback *This, REFIID riid, void **Object)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IMFClockStateSink)
        || IsEqualIID(riid, &IID_IMFSampleGrabberSinkCallback))
    {
        *Object = This;
        return S_OK;
    }

    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Grabber_AddRef(IMFSampleGrabberSinkCallback *This) { return 2; }
static ULONG WINAPI Grabber_Release(IMFSampleGrabberSinkCallback *This) { return 1; }
static HRESULT WINAPI Grabber_OnClockStart(IMFSampleGrabberSinkCallback *This, MFTIME Time, LONGLONG Offset) { return S_OK; }
static HRESULT WINAPI Grabber_OnClockStop(IMFSampleGrabberSinkCallback *This, MFTIME Time) { return S_OK; }
static HRESULT WINAPI Grabber_OnClockPause(IMFSampleGrabberSinkCallback *This, MFTIME Time) { return S_OK; }
static HRESULT WINAPI Grabber_OnClockRestart(IMFSampleGrabberSinkCallback *This, MFTIME Time) { return S_OK; }
static HRESULT WINAPI Grabber_OnClockSetRate(IMFSampleGrabberSinkCallback *This, MFTIME Time, float Rate) { return S_OK; }
static HRESULT WINAPI Grabber_OnSetPresentationClock(IMFSampleGrabberSinkCallback *This, IMFPresentationClock *Clock) { return S_OK; }
static HRESULT WINAPI Grabber_OnShutdown(IMFSampleGrabberSinkCallback *This) { return S_OK; }

static HRESULT WINAPI Grabber_OnProcessSample(IMFSampleGrabberSinkCallback *This, REFGUID Major, DWORD Flags,
                                              LONGLONG Time, LONGLONG Duration, const BYTE *Buffer, DWORD Size)
{
    SEGMENT *Segment = CONTAINING_RECORD(This, SEGMENT, Callback);

    if (!Segment->Bytes)
    {
        Segment->FirstTime = Time;
        Segment->Order = InterlockedIncrement(&Order);
    }
    Segment->Bytes += Size;
    return S_OK;
}

static IMFSampleGrabberSinkCallbackVtbl GrabberVtbl =
{
    Grabber_QueryInterface, Grabber_AddRef, Grabber_Release,
    Grabber_OnClockStart, Grabber_OnClockStop, Grabber_OnClockPause, Grabber_OnClockRestart, Grabber_OnClockSetRate,
    Grabber_OnSetPresentationClock, Grabber_OnProcessSample, Grabber_OnShutdown,
};

static DWORD SegmentBytes(int i)
{
    return SAMPLE_RATE * Lengths[i] / 1000 * BLOCK_ALIGN;
}

static BOOL WriteWave(const WCHAR *Path, DWORD Size)
{
    struct
    {
        DWORD Riff, RiffSize, Wave, Fmt, FmtSize;
        WORD Tag, Channels;
        DWORD Rate, Bytes;
        WORD Align, Bits;
        DWORD Data, DataSize;
    } Header = { 0x46464952, 36 + Size, 0x45564157, 0x20746d66, 16, 1, 2, SAMPLE_RATE, SAMPLE_RATE * BLOCK_ALIGN,
                 BLOCK_ALIGN, 16, 0x61746164, Size };
    HANDLE File;
    DWORD Written;
    BOOL Done;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;

    /* The rest of the file reads as zeros */
    Done = WriteFile(File, &Header, sizeof(Header), &Written, NULL)
           && SetFilePointer(File, sizeof(Header) + Size, NULL, FILE_BEGIN) != INVALID_SET_FILE_POINTER
           && SetEndOfFile(File);
    CloseHandle(File);
    return Done;
}

static BOOL CreateSegment(SEGMENT *Segment, int i)
{
    IMFPresentationDescriptor *Pd;
    IMFTopologyNode *SourceNode, *OutputNode;
    IMFMediaTypeHandler *Handler;
    IMFSourceResolver *Resolver;
    IMFStreamDescriptor *Sd;
    MF_OBJECT_TYPE ObjectType;
    IMFMediaType *Type;
    IMFActivate *Activate;
    WCHAR Folder[MAX_PATH];
    BOOL Selected;
    HRESULT hr;

    memset(Segment, 0, sizeof(*Segment));
    Segment->Callback.lpVtbl = &GrabberVtbl;
    GetTempPathW(MAX_PATH, Folder);
    _snwprintf(Segment->Path, _countof(Segment->Path) - 1, L"%lssequencer%d.wav", Folder, i);
    if (!WriteWave(Segment->Path, SegmentBytes(i)))
        return FALSE;

    hr = MFCreateSourceResolver(&Resolver);
    ok_hex(hr, S_OK);
    hr = IMFSourceResolver_CreateObjectFromURL(Resolver, Segment->Path, MF_RESOLUTION_MEDIASOURCE, NULL, &ObjectType,
                                               (IUnknown **)&Segment->Source);
    ok_hex(hr, S_OK);
    IMFSourceResolver_Release(Resolver);
    if (FAILED(hr))
        return FALSE;

    hr = IMFMediaSource_CreatePresentationDescriptor(Segment->Source, &Pd);
    ok_hex(hr, S_OK);
    hr = IMFPresentationDescriptor_GetStreamDescriptorByIndex(Pd, 0, &Selected, &Sd);
    ok_hex(hr, S_OK);
    hr = IMFStreamDescriptor_GetMediaTypeHandler(Sd, &Handler);
    ok_hex(hr, S_OK);
    if (FAILED(IMFMediaTypeHandler_GetCurrentMediaType(Handler, &Type)))
    {
        hr = IMFMediaTypeHandler_GetMediaTypeByIndex(Handler, 0, &Type);
        ok_hex(hr, S_OK);
        hr = IMFMediaTypeHandler_SetCurrentMediaType(Handler, Type);
        ok_hex(hr, S_OK);
    }
    hr = MFCreateSampleGrabberSinkActivate(Type, &Segment->Callback, &Activate);
    ok_hex(hr, S_OK);

    MFCreateTopology(&Segment->Topology);
    MFCreateTopologyNode(MF_TOPOLOGY_SOURCESTREAM_NODE, &SourceNode);
    IMFTopologyNode_SetUnknown(SourceNode, &MF_TOPONODE_SOURCE, (IUnknown *)Segment->Source);
    IMFTopologyNode_SetUnknown(SourceNode, &MF_TOPONODE_PRESENTATION_DESCRIPTOR, (IUnknown *)Pd);
    IMFTopologyNode_SetUnknown(SourceNode, &MF_TOPONODE_STREAM_DESCRIPTOR, (IUnknown *)Sd);
    MFCreateTopologyNode(MF_TOPOLOGY_OUTPUT_NODE, &OutputNode);
    IMFTopologyNode_SetObject(OutputNode, (IUnknown *)Activate);
    IMFTopology_AddNode(Segment->Topology, SourceNode);
    IMFTopology_AddNode(Segment->Topology, OutputNode);
    IMFTopologyNode_ConnectOutput(SourceNode, 0, OutputNode, 0);

    IMFTopologyNode_Release(SourceNode);
    IMFTopologyNode_Release(OutputNode);
    IMFActivate_Release(Activate);
    IMFMediaType_Release(Type);
    IMFMediaTypeHandler_Release(Handler);
    IMFStreamDescriptor_Release(Sd);
    IMFPresentationDescriptor_Release(Pd);
    return TRUE;
}

/* The topology that plays a segment names the sequencer as its source */
static IMFTopology *GetTopology(IMFMediaSource *Source, IMFPresentationDescriptor *Pd, SEGMENT *Expected)
{
    IMFMediaSourceTopologyProvider *Provider;
    IMFTopology *Topology = NULL, *Original = NULL;
    IMFSequencerSource *Sequencer;
    IMFMediaSource *NodeSource;
    IMFPresentationDescriptor *NodePd;
    IMFTopologyNode *Node;
    MFSequencerElementId Id = 0;
    TOPOID TopologyId = 0, ExpectedId = 0;
    UINT64 Start = 1;
    UINT32 ElementId = 0;
    HRESULT hr;

    IMFMediaSource_QueryInterface(Source, &IID_IMFSequencerSource, (void **)&Sequencer);
    hr = IMFSequencerSource_GetPresentationContext(Sequencer, Pd, &Id, &Original);
    ok_hex(hr, S_OK);
    ok_long(Id, Expected->Id);
    ok(Original == Expected->Topology, "Got topology %p instead of %p\n", Original, Expected->Topology);
    if (Original)
        IMFTopology_Release(Original);
    IMFSequencerSource_Release(Sequencer);

    IMFMediaSource_QueryInterface(Source, &IID_IMFMediaSourceTopologyProvider, (void **)&Provider);
    hr = IMFMediaSourceTopologyProvider_GetMediaSourceTopology(Provider, Pd, &Topology);
    ok_hex(hr, S_OK);
    IMFMediaSourceTopologyProvider_Release(Provider);
    if (FAILED(hr))
        return NULL;

    ok(Topology != Expected->Topology, "Got the original topology\n");
    IMFTopology_GetTopologyID(Topology, &TopologyId);
    IMFTopology_GetTopologyID(Expected->Topology, &ExpectedId);
    ok(TopologyId == ExpectedId, "Topology ids differ\n");

    IMFTopology_GetNode(Topology, 0, &Node);
    hr = IMFTopologyNode_GetUnknown(Node, &MF_TOPONODE_SOURCE, &IID_IMFMediaSource, (void **)&NodeSource);
    ok_hex(hr, S_OK);
    ok(NodeSource == Source, "Got source %p instead of %p\n", NodeSource, Source);
    IMFMediaSource_Release(NodeSource);
    hr = IMFTopologyNode_GetUnknown(Node, &MF_TOPONODE_PRESENTATION_DESCRIPTOR, &IID_IMFPresentationDescriptor, (void **)&NodePd);
    ok_hex(hr, S_OK);
    IMFMediaSource_QueryInterface(Source, &IID_IMFSequencerSource, (void **)&Sequencer);
    Id = 0;
    hr = IMFSequencerSource_GetPresentationContext(Sequencer, NodePd, &Id, NULL);
    ok_hex(hr, S_OK);
    ok_long(Id, Expected->Id);
    IMFSequencerSource_Release(Sequencer);
    IMFPresentationDescriptor_Release(NodePd);
    hr = IMFTopologyNode_GetUINT32(Node, &MF_TOPONODE_SEQUENCE_ELEMENTID, &ElementId);
    ok_hex(hr, S_OK);
    ok_long(ElementId, Expected->Id);
    hr = IMFTopologyNode_GetUINT64(Node, &MF_TOPONODE_MEDIASTART, &Start);
    ok_hex(hr, S_OK);
    ok(Start == 0, "Got start %I64u\n", Start);
    IMFTopologyNode_Release(Node);

    return Topology;
}

/* Play from the given segment on, or from the start if it is negative */
static void Test_Play(int First)
{
    IMFPresentationDescriptor *Pd, *Next;
    DWORD Started = 0, Ended = 0, Ends = 0, Announced = 0, Played = 0, Status;
    IMFSequencerSource *Sequencer;
    IMFMediaSession *Session;
    IMFTopology *Topology;
    IMFMediaSource *Source;
    BOOL Closed = FALSE;
    DWORD Flags = 0, Idle = 0;
    MediaEventType Type;
    IMFMediaEvent *Event;
    PROPVARIANT Value;
    HRESULT hr, EventStatus;
    UINT64 Duration = 0;
    MFSequencerElementId Id;
    int i, First0 = max(First, 0);
    LONGLONG Offset = 100 * MILLISECOND;

    trace("First segment %d\n", First);
    Order = 0;

    hr = MFCreateSequencerSource(NULL, &Sequencer);
    ok_hex(hr, S_OK);
    hr = IMFSequencerSource_QueryInterface(Sequencer, &IID_IMFMediaSource, (void **)&Source);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    for (i = 0; i < SEGMENTS; i++)
    {
        if (!CreateSegment(&Segments[i], i))
        {
            skip("No segment %d\n", i);
            return;
        }
        hr = IMFSequencerSource_AppendTopology(Sequencer, Segments[i].Topology,
                                               i == SEGMENTS - 1 ? SequencerTopologyFlags_Last : 0, &Segments[i].Id);
        ok_hex(hr, S_OK);
        ok(Segments[i].Id == i + 1, "Got id %lu\n", Segments[i].Id);
    }

    hr = IMFMediaSource_GetCharacteristics(Source, &Flags);
    ok_hex(hr, S_OK);
    ok(Flags & MFMEDIASOURCE_CAN_SEEK, "Got characteristics %#lx\n", Flags);

    hr = IMFMediaSource_CreatePresentationDescriptor(Source, &Pd);
    ok_hex(hr, S_OK);
    hr = IMFPresentationDescriptor_GetUINT64(Pd, &MF_PD_DURATION, &Duration);
    ok_hex(hr, S_OK);
    ok(Duration == Lengths[0] * MILLISECOND, "Got duration %I64u\n", Duration);

    hr = MFCreateMediaSession(NULL, &Session);
    ok_hex(hr, S_OK);
    Topology = GetTopology(Source, Pd, &Segments[0]);
    IMFPresentationDescriptor_Release(Pd);
    hr = IMFMediaSession_SetTopology(Session, 0, Topology);
    ok_hex(hr, S_OK);
    IMFTopology_Release(Topology);

    PropVariantInit(&Value);
    if (First >= 0)
    {
        hr = MFCreateSequencerSegmentOffset(Segments[First].Id, Offset, &Value);
        ok_hex(hr, S_OK);
        hr = IMFMediaSession_Start(Session, &TIME_FORMAT_SEGMENT_OFFSET, &Value);
    }
    else
    {
        hr = IMFMediaSession_Start(Session, NULL, &Value);
    }
    ok_hex(hr, S_OK);
    PropVariantClear(&Value);

    while (!Closed && Idle < 500)
    {
        hr = IMFMediaSession_GetEvent(Session, MF_EVENT_FLAG_NO_WAIT, &Event);
        if (hr == MF_E_NO_EVENTS_AVAILABLE)
        {
            Sleep(10);
            Idle++;
            continue;
        }
        ok_hex(hr, S_OK);
        if (FAILED(hr))
            break;

        Idle = 0;
        IMFMediaEvent_GetType(Event, &Type);
        IMFMediaEvent_GetStatus(Event, &EventStatus);
        IMFMediaEvent_GetValue(Event, &Value);
        ok(EventStatus == S_OK, "Event %lu has status %#lx\n", Type, EventStatus);

        switch (Type)
        {
            case MESessionStarted:
                Started++;
                break;

            case MENewPresentation:
                Announced++;
                hr = IUnknown_QueryInterface(Value.punkVal, &IID_IMFPresentationDescriptor, (void **)&Next);
                ok_hex(hr, S_OK);
                Id = 0;
                hr = IMFSequencerSource_GetPresentationContext(Sequencer, Next, &Id, NULL);
                ok_hex(hr, S_OK);
                ok(Id > 1 && Id <= SEGMENTS, "Announced %lu\n", Id);
                if (Id > 1 && Id <= SEGMENTS && (Topology = GetTopology(Source, Next, &Segments[Id - 1])))
                {
                    hr = IMFMediaSession_SetTopology(Session, 0, Topology);
                    ok_hex(hr, S_OK);
                    IMFTopology_Release(Topology);
                }
                IMFPresentationDescriptor_Release(Next);
                break;

            case MESessionTopologyStatus:
                Status = 0;
                IMFMediaEvent_GetUINT32(Event, &MF_EVENT_TOPOLOGY_STATUS, (UINT32 *)&Status);
                if (Status == MF_TOPOSTATUS_ENDED)
                    Played++;
                break;

            case MEEndOfPresentation:
                Ends++;
                break;

            case MESessionEnded:
                Ended++;
                hr = IMFMediaSession_Close(Session);
                ok_hex(hr, S_OK);
                break;

            case MESessionClosed:
                Closed = TRUE;
                break;
        }
        PropVariantClear(&Value);
        IMFMediaEvent_Release(Event);
    }

    ok(Closed, "The session did not close\n");
    ok_long(Started, 1);
    ok_long(Ends, 1);
    ok_long(Ended, 1);
    ok(Played >= SEGMENTS - First0, "%lu topologies ended\n", Played);
    ok(Announced >= SEGMENTS - 1 - First0, "%lu presentations announced\n", Announced);

    for (i = 0; i < SEGMENTS; i++)
    {
        if (i < First0)
        {
            ok(Segments[i].Bytes == 0, "Segment %d played %lu bytes\n", i, Segments[i].Bytes);
            continue;
        }
        ok(Segments[i].Order == i - First0 + 1, "Segment %d played at %ld\n", i, Segments[i].Order);
        if (i == First)
        {
            ok(Segments[i].Bytes && Segments[i].Bytes < SegmentBytes(i), "Segment %d played %lu bytes\n", i, Segments[i].Bytes);
            ok(Segments[i].FirstTime >= Offset - 50 * MILLISECOND, "Segment %d started at %I64d\n", i, Segments[i].FirstTime);
        }
        else
        {
            ok(Segments[i].Bytes == SegmentBytes(i), "Segment %d played %lu of %lu bytes\n", i, Segments[i].Bytes, SegmentBytes(i));
        }
    }

    /* This takes the sources of the segments with it */
    hr = IMFMediaSource_Shutdown(Source);
    ok_hex(hr, S_OK);
    hr = IMFMediaSource_GetCharacteristics(Segments[0].Source, &Flags);
    ok_hex(hr, MF_E_SHUTDOWN);
    hr = IMFSequencerSource_AppendTopology(Sequencer, Segments[0].Topology, 0, &Id);
    ok_hex(hr, MF_E_SHUTDOWN);

    IMFMediaSession_Shutdown(Session);
    IMFMediaSession_Release(Session);
    IMFMediaSource_Release(Source);
    IMFSequencerSource_Release(Sequencer);
    for (i = 0; i < SEGMENTS; i++)
    {
        IMFTopology_Release(Segments[i].Topology);
        IMFMediaSource_Release(Segments[i].Source);
        DeleteFileW(Segments[i].Path);
    }
}

static void Test_Arguments(void)
{
    static const GUID *const Interfaces[] =
    {
        &IID_IMFMediaSource, &IID_IMFMediaEventGenerator, &IID_IMFMediaSourceTopologyProvider, &IID_IMFGetService
    };
    IMFSequencerSource *Sequencer;
    MFSequencerElementId Id;
    IMFMediaSource *Source;
    IMFMediaEvent *Event;
    MediaEventType Type;
    PROPVARIANT Value;
    IUnknown *Object;
    DWORD Flags = 1;
    HRESULT hr, Status;
    int i;

    hr = MFCreateSequencerSource(NULL, &Sequencer);
    ok_hex(hr, S_OK);

    for (i = 0; i < _countof(Interfaces); i++)
    {
        hr = IMFSequencerSource_QueryInterface(Sequencer, Interfaces[i], (void **)&Object);
        ok(hr == S_OK, "Interface %d: %#lx\n", i, hr);
        if (SUCCEEDED(hr))
            IUnknown_Release(Object);
    }

    IMFSequencerSource_QueryInterface(Sequencer, &IID_IMFMediaSource, (void **)&Source);
    if (!Source)
        return;

    hr = IMFMediaSource_GetCharacteristics(Source, &Flags);
    ok_hex(hr, S_OK);
    ok_hex(Flags, 0);
    hr = IMFSequencerSource_AppendTopology(Sequencer, NULL, 0, &Id);
    ok_hex(hr, E_INVALIDARG);
    hr = IMFSequencerSource_DeleteTopology(Sequencer, 77);
    ok_hex(hr, MF_E_SEQUENCER_UNKNOWN_SEGMENT_ID);
    hr = IMFSequencerSource_UpdateTopologyFlags(Sequencer, 77, SequencerTopologyFlags_Last);
    ok_hex(hr, MF_E_SEQUENCER_UNKNOWN_SEGMENT_ID);

    /* This one is only told about later */
    if (CreateSegment(&Segments[0], 0))
    {
        hr = IMFSequencerSource_UpdateTopology(Sequencer, 77, Segments[0].Topology);
        ok_hex(hr, S_OK);
        for (i = 0; i < 100; i++)
        {
            hr = IMFMediaSource_GetEvent(Source, MF_EVENT_FLAG_NO_WAIT, &Event);
            if (hr != MF_E_NO_EVENTS_AVAILABLE)
                break;
            Sleep(10);
        }
        ok_hex(hr, S_OK);
        if (SUCCEEDED(hr))
        {
            IMFMediaEvent_GetType(Event, &Type);
            IMFMediaEvent_GetStatus(Event, &Status);
            IMFMediaEvent_GetValue(Event, &Value);
            ok_long(Type, MESequencerSourceTopologyUpdated);
            ok_hex(Status, MF_E_SEQUENCER_UNKNOWN_SEGMENT_ID);
            ok_int(Value.vt, VT_UI4);
            ok_long(Value.ulVal, 77);
            IMFMediaEvent_Release(Event);
        }
        IMFMediaSource_Shutdown(Segments[0].Source);
        IMFTopology_Release(Segments[0].Topology);
        IMFMediaSource_Release(Segments[0].Source);
        DeleteFileW(Segments[0].Path);
    }

    hr = IMFMediaSource_Shutdown(Source);
    ok_hex(hr, S_OK);
    IMFMediaSource_Release(Source);
    IMFSequencerSource_Release(Sequencer);
}

START_TEST(Sequencer)
{
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    Test_Arguments();
    Test_Play(-1);
    Test_Play(1);

    MFShutdown();
    CoUninitialize();
}
