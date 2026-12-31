/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what the sink of a running topology notices when the next topology uses it too
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include "TestSource.h"
#include "TestTransform.h"

#define OTHER_RATE 48000
#define FIRST_SAMPLES 8
/* The audio renderer holds some samples back. */
#define FIRST_AUDIO_SAMPLES 20
#define QUEUE_AUDIO_AFTER 8
#define SECOND_SAMPLES 3
#define QUEUE_AFTER 3

/* A transform in front of the sink, the same one in both topologies. The strict ones take no type while they are at
 * work. The nodes hold an activation object, except for SHARED_TRANSFORM. */
typedef enum { NO_TRANSFORM, SHARED_TRANSFORM, SHARED_ACTIVATE, STRICT_ACTIVATE, STRICT_OPTIONAL } TRANSFORM_USE;

typedef struct
{
    const char *Name;
    UINT32 SecondRate;
    BOOL WhilePaused;
    /* The sequencer source goes on with the second topology, a queued topology alone is not played. */
    BOOL Sequenced;
    /* Plays silence through the audio renderer. */
    BOOL AudioRenderer;
    /* The session is started again after its end. */
    BOOL StartAgain;
    /* What reaches the sink from the first start on, see GetCourse(). */
    const char *Expected;
    TRANSFORM_USE Transform;
    WORD NodeCount;
} NEXT_TEST;

/* What happened to the sink, one letter each, see AddLetter() calls. */
static CHAR Log[128];
static LONG LogLength;

static CRITICAL_SECTION Lock;
static IMFMediaEventQueue *SinkQueue;
static IMFMediaType *CurrentType;
static IMFPresentationClock *SinkClock;
static BOOL SinkRunning;
static LONG FirstSamples, SecondSamples;
static IMFPresentationDescriptor *NextPresentation;
/* The size of the topology that was set last. */
static WORD ResolvedNodes;

static void AddLetter(CHAR Letter)
{
    LONG Index = InterlockedIncrement(&LogLength) - 1;

    if (Index < (LONG)ARRAYSIZE(Log) - 1)
        Log[Index] = Letter;
}

static ULONG WINAPI Static_AddRef(void *Iface) { return 2; }
static ULONG WINAPI Static_Release(void *Iface) { return 1; }

static IMFMediaSink MediaSink;
static IMFStreamSink StreamSink;
static IMFClockStateSink ClockSink;
static IMFMediaTypeHandler Handler;

static HRESULT WINAPI Handler_QueryInterface(IMFMediaTypeHandler *Iface, REFIID riid, void **Object)
{
    BOOL Known = IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IMFMediaTypeHandler);

    *Object = Known ? Iface : NULL;
    return Known ? S_OK : E_NOINTERFACE;
}

static HRESULT WINAPI Handler_IsMediaTypeSupported(IMFMediaTypeHandler *Iface, IMFMediaType *Type, IMFMediaType **Closest)
{
    if (Closest)
        *Closest = NULL;
    return S_OK;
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
    IMFMediaType *Old;
    UINT32 Rate = 0;

    if (!Type)
        return E_POINTER;
    IMFMediaType_GetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &Rate);
    AddLetter(Rate == SAMPLE_RATE ? 'a' : 'b');

    IMFMediaType_AddRef(Type);
    EnterCriticalSection(&Lock);
    Old = CurrentType;
    CurrentType = Type;
    LeaveCriticalSection(&Lock);
    if (Old)
        IMFMediaType_Release(Old);
    return S_OK;
}

static HRESULT WINAPI Handler_GetCurrentMediaType(IMFMediaTypeHandler *Iface, IMFMediaType **Type)
{
    HRESULT hr = MF_E_NOT_INITIALIZED;

    EnterCriticalSection(&Lock);
    if (CurrentType)
    {
        *Type = CurrentType;
        IMFMediaType_AddRef(*Type);
        hr = S_OK;
    }
    LeaveCriticalSection(&Lock);
    return hr;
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
    Handler_GetMajorType,
};
static IMFMediaTypeHandler Handler = { &HandlerVtbl };

static void QueueSinkEvent(MediaEventType Type)
{
    IMFMediaEventQueue_QueueEventParamVar(SinkQueue, Type, &NoGuid, S_OK, NULL);
}

static HRESULT WINAPI ClockSink_QueryInterface(IMFClockStateSink *Iface, REFIID riid, void **Object)
{
    return IMFMediaSink_QueryInterface(&MediaSink, riid, Object);
}

static HRESULT WINAPI ClockSink_OnClockStart(IMFClockStateSink *Iface, MFTIME Time, LONGLONG Offset)
{
    AddLetter('S');
    SinkRunning = TRUE;
    QueueSinkEvent(MEStreamSinkStarted);
    QueueSinkEvent(MEStreamSinkRequestSample);
    return S_OK;
}

static HRESULT WINAPI ClockSink_OnClockStop(IMFClockStateSink *Iface, MFTIME Time)
{
    AddLetter('X');
    SinkRunning = FALSE;
    QueueSinkEvent(MEStreamSinkStopped);
    return S_OK;
}

static HRESULT WINAPI ClockSink_OnClockPause(IMFClockStateSink *Iface, MFTIME Time)
{
    AddLetter('P');
    SinkRunning = FALSE;
    QueueSinkEvent(MEStreamSinkPaused);
    return S_OK;
}

static HRESULT WINAPI ClockSink_OnClockRestart(IMFClockStateSink *Iface, MFTIME Time)
{
    AddLetter('R');
    SinkRunning = TRUE;
    QueueSinkEvent(MEStreamSinkStarted);
    QueueSinkEvent(MEStreamSinkRequestSample);
    return S_OK;
}

static HRESULT WINAPI ClockSink_OnClockSetRate(IMFClockStateSink *Iface, MFTIME Time, float Rate)
{
    return S_OK;
}

static IMFClockStateSinkVtbl ClockSinkVtbl =
{
    ClockSink_QueryInterface,
    (void *)Static_AddRef,
    (void *)Static_Release,
    ClockSink_OnClockStart,
    ClockSink_OnClockStop,
    ClockSink_OnClockPause,
    ClockSink_OnClockRestart,
    ClockSink_OnClockSetRate,
};
static IMFClockStateSink ClockSink = { &ClockSinkVtbl };

static HRESULT WINAPI StreamSink_QueryInterface(IMFStreamSink *Iface, REFIID riid, void **Object)
{
    if (IsEqualIID(riid, &IID_IMFMediaTypeHandler))
        *Object = &Handler;
    else if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IMFMediaEventGenerator)
             || IsEqualIID(riid, &IID_IMFStreamSink))
        *Object = Iface;
    else
        *Object = NULL;
    return *Object ? S_OK : E_NOINTERFACE;
}

static HRESULT WINAPI StreamSink_GetEvent(IMFStreamSink *Iface, DWORD Flags, IMFMediaEvent **Event)
{
    return IMFMediaEventQueue_GetEvent(SinkQueue, Flags, Event);
}

static HRESULT WINAPI StreamSink_BeginGetEvent(IMFStreamSink *Iface, IMFAsyncCallback *Callback, IUnknown *State)
{
    return IMFMediaEventQueue_BeginGetEvent(SinkQueue, Callback, State);
}

static HRESULT WINAPI StreamSink_EndGetEvent(IMFStreamSink *Iface, IMFAsyncResult *Result, IMFMediaEvent **Event)
{
    return IMFMediaEventQueue_EndGetEvent(SinkQueue, Result, Event);
}

static HRESULT WINAPI StreamSink_QueueEvent(IMFStreamSink *Iface, MediaEventType Type, REFGUID Extended, HRESULT Status,
                                            const PROPVARIANT *Value)
{
    return IMFMediaEventQueue_QueueEventParamVar(SinkQueue, Type, Extended, Status, Value);
}

static HRESULT WINAPI StreamSink_GetMediaSink(IMFStreamSink *Iface, IMFMediaSink **Sink)
{
    *Sink = &MediaSink;
    return S_OK;
}

static HRESULT WINAPI StreamSink_GetIdentifier(IMFStreamSink *Iface, DWORD *Id)
{
    *Id = 0;
    return S_OK;
}

static HRESULT WINAPI StreamSink_GetMediaTypeHandler(IMFStreamSink *Iface, IMFMediaTypeHandler **Ret)
{
    *Ret = &Handler;
    return S_OK;
}

static HRESULT WINAPI StreamSink_ProcessSample(IMFStreamSink *Iface, IMFSample *Sample)
{
    IMFMediaBuffer *Buffer;
    BYTE *Data, Fill = 0;

    if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(Sample, &Buffer)))
    {
        if (SUCCEEDED(IMFMediaBuffer_Lock(Buffer, &Data, NULL, NULL)))
        {
            Fill = Data[0];
            IMFMediaBuffer_Unlock(Buffer);
        }
        IMFMediaBuffer_Release(Buffer);
    }

    AddLetter('0' + Fill);
    InterlockedIncrement(Fill == 1 ? &FirstSamples : &SecondSamples);
    return S_OK;
}

static HRESULT WINAPI StreamSink_PlaceMarker(IMFStreamSink *Iface, MFSTREAMSINK_MARKER_TYPE Type,
                                             const PROPVARIANT *Value, const PROPVARIANT *Context)
{
    AddLetter(Type == MFSTREAMSINK_MARKER_ENDOFSEGMENT ? 'E' : 'M');
    return IMFMediaEventQueue_QueueEventParamVar(SinkQueue, MEStreamSinkMarker, &NoGuid, S_OK, Context);
}

static HRESULT WINAPI StreamSink_Flush(IMFStreamSink *Iface)
{
    AddLetter('F');
    return S_OK;
}

static IMFStreamSinkVtbl StreamSinkVtbl =
{
    StreamSink_QueryInterface,
    (void *)Static_AddRef,
    (void *)Static_Release,
    StreamSink_GetEvent,
    StreamSink_BeginGetEvent,
    StreamSink_EndGetEvent,
    StreamSink_QueueEvent,
    StreamSink_GetMediaSink,
    StreamSink_GetIdentifier,
    StreamSink_GetMediaTypeHandler,
    StreamSink_ProcessSample,
    StreamSink_PlaceMarker,
    StreamSink_Flush,
};
static IMFStreamSink StreamSink = { &StreamSinkVtbl };

static HRESULT WINAPI MediaSink_QueryInterface(IMFMediaSink *Iface, REFIID riid, void **Object)
{
    if (IsEqualIID(riid, &IID_IMFClockStateSink))
        *Object = &ClockSink;
    else if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IMFMediaSink))
        *Object = Iface;
    else
        *Object = NULL;
    return *Object ? S_OK : E_NOINTERFACE;
}

static HRESULT WINAPI MediaSink_GetCharacteristics(IMFMediaSink *Iface, DWORD *Flags)
{
    *Flags = MEDIASINK_FIXED_STREAMS;
    return S_OK;
}

static HRESULT WINAPI MediaSink_AddStreamSink(IMFMediaSink *Iface, DWORD Id, IMFMediaType *Type, IMFStreamSink **Sink)
{
    return MF_E_STREAMSINKS_FIXED;
}

static HRESULT WINAPI MediaSink_RemoveStreamSink(IMFMediaSink *Iface, DWORD Id)
{
    return MF_E_STREAMSINKS_FIXED;
}

static HRESULT WINAPI MediaSink_GetStreamSinkCount(IMFMediaSink *Iface, DWORD *Count)
{
    *Count = 1;
    return S_OK;
}

static HRESULT WINAPI MediaSink_GetStreamSink(IMFMediaSink *Iface, DWORD Index, IMFStreamSink **Sink)
{
    *Sink = Index ? NULL : &StreamSink;
    return Index ? MF_E_INVALIDINDEX : S_OK;
}

static HRESULT WINAPI MediaSink_SetPresentationClock(IMFMediaSink *Iface, IMFPresentationClock *Clock)
{
    if (SinkClock)
    {
        IMFPresentationClock_RemoveClockStateSink(SinkClock, &ClockSink);
        IMFPresentationClock_Release(SinkClock);
    }
    SinkClock = Clock;
    if (Clock)
    {
        IMFPresentationClock_AddRef(Clock);
        return IMFPresentationClock_AddClockStateSink(Clock, &ClockSink);
    }
    return S_OK;
}

static HRESULT WINAPI MediaSink_GetPresentationClock(IMFMediaSink *Iface, IMFPresentationClock **Clock)
{
    if (!SinkClock)
        return MF_E_NO_CLOCK;
    *Clock = SinkClock;
    IMFPresentationClock_AddRef(*Clock);
    return S_OK;
}

static HRESULT WINAPI MediaSink_Shutdown(IMFMediaSink *Iface)
{
    AddLetter('Z');
    return MediaSink_SetPresentationClock(Iface, NULL);
}

static IMFMediaSinkVtbl MediaSinkVtbl =
{
    MediaSink_QueryInterface,
    (void *)Static_AddRef,
    (void *)Static_Release,
    MediaSink_GetCharacteristics,
    MediaSink_AddStreamSink,
    MediaSink_RemoveStreamSink,
    MediaSink_GetStreamSinkCount,
    MediaSink_GetStreamSink,
    MediaSink_GetStreamSink,
    MediaSink_SetPresentationClock,
    MediaSink_GetPresentationClock,
    MediaSink_Shutdown,
};
static IMFMediaSink MediaSink = { &MediaSinkVtbl };

/* Returns TRUE once the session has ended. */
static BOOL TakeEvents(const NEXT_TEST *Test, IMFMediaSession *Session, BOOL *Set, BOOL *Paused)
{
    MediaEventType Type;
    IMFMediaEvent *Event;
    HRESULT Status;
    BOOL Ended = FALSE;
    PROPVARIANT Value;
    IMFTopology *Topology;

    while (IMFMediaSession_GetEvent(Session, MF_EVENT_FLAG_NO_WAIT, &Event) == S_OK)
    {
        Type = MEUnknown;
        Status = E_FAIL;
        IMFMediaEvent_GetType(Event, &Type);
        IMFMediaEvent_GetStatus(Event, &Status);
        ok(Status == S_OK, "%s: event %lu has status 0x%lx\n", Test->Name, Type, Status);
        switch (Type)
        {
            case MESessionTopologySet:
                PropVariantInit(&Value);
                IMFMediaEvent_GetValue(Event, &Value);
                if (Value.vt == VT_UNKNOWN && Value.punkVal
                    && SUCCEEDED(IUnknown_QueryInterface(Value.punkVal, &IID_IMFTopology, (void **)&Topology)))
                {
                    IMFTopology_GetNodeCount(Topology, &ResolvedNodes);
                    IMFTopology_Release(Topology);
                }
                PropVariantClear(&Value);
                *Set = TRUE;
                break;
            case MESessionPaused:
                *Paused = TRUE;
                break;
            case MENewPresentation:
                PropVariantInit(&Value);
                IMFMediaEvent_GetValue(Event, &Value);
                if (!NextPresentation && Value.vt == VT_UNKNOWN && Value.punkVal)
                    IUnknown_QueryInterface(Value.punkVal, &IID_IMFPresentationDescriptor, (void **)&NextPresentation);
                PropVariantClear(&Value);
                break;
            case MESessionEnded:
                Ended = TRUE;
                break;
            default:
                break;
        }
        IMFMediaEvent_Release(Event);
    }
    return Ended;
}

/* The samples, types and markers in the log. Windows sets the same type again whenever it starts, that is left out. */
static void GetCourse(CHAR *Course)
{
    const CHAR *From = strchr(Log, 'S');
    BOOL Halted = FALSE;

    for (; From && *From; From++)
    {
        if (strchr("P|RS", *From))
            Halted = *From == 'P' || *From == '|';
        else if (strchr("12EM", *From) || (strchr("ab", *From) && !Halted))
            *Course++ = *From;
    }
    *Course = 0;
}

static void EndSource(TEST_SOURCE *Source)
{
    if (Source->PresentationEnded || !Source->StreamEndTick)
        return;
    Source->PresentationEnded = TRUE;
    IMFMediaEventQueue_QueueEventParamVar(Source->SourceQueue, MEEndOfPresentation, &NoGuid, S_OK, NULL);
}

static HRESULT GetSequencedTopology(IMFSequencerSource *Sequencer, IMFPresentationDescriptor *Presentation,
                                    IMFTopology **Topology)
{
    IMFMediaSourceTopologyProvider *Provider;
    HRESULT hr;

    hr = IMFSequencerSource_QueryInterface(Sequencer, &IID_IMFMediaSourceTopologyProvider, (void **)&Provider);
    if (FAILED(hr))
        return hr;
    hr = IMFMediaSourceTopologyProvider_GetMediaSourceTopology(Provider, Presentation, Topology);
    IMFMediaSourceTopologyProvider_Release(Provider);
    return hr;
}

static void PlayBoth(const NEXT_TEST *Test, IMFMediaSession *Session, TEST_SOURCE *Sources, IMFTopology *Second,
                     IMFSequencerSource *Sequencer)
{
    BOOL Again = Test->StartAgain, Queued = FALSE, Set = FALSE, Paused = FALSE, Resumed = !Test->WhilePaused, Ended = FALSE;
    DWORD Begin = GetTickCount(), LastRequest = Begin, SetTick = NO_TICK;
    CHAR WhileSetting[ARRAYSIZE(Log)] = "?", Course[ARRAYSIZE(Log)];
    UINT Progress;
    LONG QueuedAt = 0;
    PROPVARIANT Start;
    HRESULT hr;

    PropVariantInit(&Start);
    hr = IMFMediaSession_Start(Session, &NoGuid, &Start);
    ok(hr == S_OK, "%s: Start returned 0x%lx\n", Test->Name, hr);

    while (GetTickCount() - Begin < 8000 && !Ended)
    {
        Ended = TakeEvents(Test, Session, &Set, &Paused);
        if (Ended && Again)
        {
            AddLetter('|');
            hr = IMFMediaSession_Start(Session, &NoGuid, &Start);
            ok(hr == S_OK, "%s: starting again returned 0x%lx\n", Test->Name, hr);
            Again = Ended = FALSE;
        }

        Progress = Test->AudioRenderer ? Sources[0].Sent : (UINT)FirstSamples;
        if (!Queued && Progress >= (Test->AudioRenderer ? QUEUE_AUDIO_AFTER : QUEUE_AFTER) && (!Sequencer || NextPresentation))
        {
            if (Test->WhilePaused)
            {
                hr = IMFMediaSession_Pause(Session);
                ok(hr == S_OK, "%s: Pause returned 0x%lx\n", Test->Name, hr);
                Paused = FALSE;
                while (!Paused && GetTickCount() - Begin < 8000)
                {
                    TakeEvents(Test, Session, &Set, &Paused);
                    Sleep(1);
                }
            }
            if (Sequencer)
            {
                hr = GetSequencedTopology(Sequencer, NextPresentation, &Second);
                ok(hr == S_OK, "%s: no second topology, 0x%lx\n", Test->Name, hr);
                if (FAILED(hr))
                    break;
            }
            AddLetter('(');
            AddTransformCall('(', NULL);
            QueuedAt = LogLength;
            Set = FALSE;
            hr = IMFMediaSession_SetTopology(Session, 0, Second);
            ok(hr == S_OK, "%s: second SetTopology returned 0x%lx\n", Test->Name, hr);
            if (Sequencer)
                IMFTopology_Release(Second);
            Queued = TRUE;
        }

        if (Queued && Set && !SetTick)
        {
            strcpy(WhileSetting, Log + min(QueuedAt, (LONG)ARRAYSIZE(Log) - 1));
            AddLetter(')');
            AddTransformCall(')', NULL);
            SetTick = max(GetTickCount(), 1);
            if (Test->WhilePaused)
            {
                hr = IMFMediaSession_Start(Session, &NoGuid, &Start);
                ok(hr == S_OK, "%s: resuming returned 0x%lx\n", Test->Name, hr);
                Resumed = TRUE;
            }
        }

        /* The sink plays a sample in 40 ms. */
        if (SinkRunning && Resumed && GetTickCount() - LastRequest >= 40)
        {
            LastRequest = GetTickCount();
            QueueSinkEvent(MEStreamSinkRequestSample);
        }
        else if (SinkRunning && !Queued && GetTickCount() - LastRequest >= 40)
        {
            LastRequest = GetTickCount();
            QueueSinkEvent(MEStreamSinkRequestSample);
        }

        EndSource(&Sources[0]);
        EndSource(&Sources[1]);
        Sleep(1);
    }

    ok(Ended, "%s: the session did not end, log %s\n", Test->Name, Log);
    ok(SetTick != NO_TICK, "%s: the second topology was not set\n", Test->Name);
    ok(Sources[0].Sent == Sources[0].Samples, "%s: the first source sent %u samples\n", Test->Name, Sources[0].Sent);
    ok(Sources[1].Sent == (Test->Sequenced ? Sources[1].Samples : 0), "%s: the second source sent %u samples\n",
       Test->Name, Sources[1].Sent);
    if (Test->AudioRenderer)
        return;

    if (Test->Transform)
    {
        ok(ResolvedNodes == Test->NodeCount, "%s: %u nodes, expected %u\n", Test->Name, ResolvedNodes, Test->NodeCount);
        if (Test->Transform != SHARED_TRANSFORM)
            ok(!strpbrk(strchr(TransformLog, '(') ? strchr(TransformLog, '(') : "", "ioIO"),
               "%s: the running transform got a type, calls %s\n", Test->Name, TransformLog);
        ok(!strpbrk(TransformLog, "HD"), "%s: the transform was given up, calls %s\n", Test->Name, TransformLog);
    }
    ok(!strpbrk(WhileSetting, "ab?"), "%s: the running sink got a type, log %s\n", Test->Name, Log);
    GetCourse(Course);
    ok(strcmp(Course, Test->Expected) == 0, "%s: got %s, expected %s, log %s\n", Test->Name, Course, Test->Expected, Log);
}

static HRESULT InsertTransform(IMFTopology *Topology, IUnknown *Object, BOOL Optional)
{
    IMFTopologyNode *SourceNode = NULL, *SinkNode = NULL, *Node;
    HRESULT hr;

    hr = MFCreateTopologyNode(MF_TOPOLOGY_TRANSFORM_NODE, &Node);
    if (FAILED(hr))
        return hr;
    IMFTopologyNode_SetObject(Node, Object);
    if (Optional)
        IMFTopologyNode_SetUINT32(Node, &MF_TOPONODE_CONNECT_METHOD, MF_CONNECT_AS_OPTIONAL);
    IMFTopology_AddNode(Topology, Node);
    hr = IMFTopology_GetNode(Topology, 0, &SourceNode);
    if (SUCCEEDED(hr))
        hr = IMFTopology_GetNode(Topology, 1, &SinkNode);
    if (SUCCEEDED(hr))
        hr = IMFTopologyNode_ConnectOutput(SourceNode, 0, Node, 0);
    if (SUCCEEDED(hr))
        hr = IMFTopologyNode_ConnectOutput(Node, 0, SinkNode, 0);
    if (SourceNode)
        IMFTopologyNode_Release(SourceNode);
    if (SinkNode)
        IMFTopologyNode_Release(SinkNode);
    IMFTopologyNode_Release(Node);
    return hr;
}

static void TestNext(const NEXT_TEST *Test)
{
    IMFTopology *Topologies[2] = { NULL, NULL };
    IMFMediaType *Types[2] = { NULL, NULL };
    IMFPresentationDescriptor *Presentation = NULL;
    IMFSequencerSource *Sequencer = NULL;
    IMFMediaSession *Session = NULL;
    IMFMediaSource *Playlist = NULL;
    IMFTopology *First = NULL;
    MFSequencerElementId Id;
    TEST_SOURCE Sources[2];
    IMFActivate *Renderer = NULL, *Activate = NULL;
    HRESULT hr = S_OK;
    IUnknown *Object;
    UINT i, Count;

    if (Test->AudioRenderer)
    {
        hr = MFCreateAudioRendererActivate(&Renderer);
        ok(hr == S_OK, "%s: creating the renderer returned 0x%lx\n", Test->Name, hr);
        if (FAILED(hr))
            return;
        hr = IMFActivate_ActivateObject(Renderer, &IID_IMFMediaSink, (void **)&Object);
        if (FAILED(hr))
        {
            skip("%s: no sound output, 0x%lx\n", Test->Name, hr);
            IMFActivate_Release(Renderer);
            return;
        }
        IUnknown_Release(Object);
    }

    ResetTransforms(Test->Transform >= STRICT_ACTIVATE);
    ZeroMemory(Log, sizeof(Log));
    ZeroMemory(Sources, sizeof(Sources));
    LogLength = FirstSamples = SecondSamples = 0;
    SinkRunning = FALSE;

    hr = MFCreateEventQueue(&SinkQueue);
    if (SUCCEEDED(hr) && Test->Transform)
        hr = CreateTestActivate(&Activate);
    if (SUCCEEDED(hr) && Test->Transform == SHARED_TRANSFORM)
    {
        hr = IMFActivate_ActivateObject(Activate, &IID_IMFTransform, (void **)&Object);
        ZeroMemory(TransformLog, sizeof(TransformLog));
        TransformLogLength = 0;
    }
    for (i = 0; i < ARRAYSIZE(Sources) && SUCCEEDED(hr); i++)
    {
        Types[i] = CreateType(i ? Test->SecondRate : SAMPLE_RATE);
        Count = i ? SECOND_SAMPLES : (Test->AudioRenderer ? FIRST_AUDIO_SAMPLES : FIRST_SAMPLES);
        hr = Types[i] ? CreateSource(&Sources[i], Types[i], Count) : E_OUTOFMEMORY;
        Sources[i].Fill = Test->AudioRenderer ? 0 : (BYTE)(i + 1);
        if (SUCCEEDED(hr))
            hr = CreateTopology(&Sources[i], Renderer ? (IUnknown *)Renderer : (IUnknown *)&StreamSink, &Topologies[i]);
        if (SUCCEEDED(hr) && Test->Transform)
            hr = InsertTransform(Topologies[i], Test->Transform == SHARED_TRANSFORM ? Object : (IUnknown *)Activate,
                                 Test->Transform == STRICT_OPTIONAL);
    }
    if (SUCCEEDED(hr) && Test->Sequenced)
    {
        hr = MFCreateSequencerSource(NULL, &Sequencer);
        for (i = 0; i < ARRAYSIZE(Topologies) && SUCCEEDED(hr); i++)
            hr = IMFSequencerSource_AppendTopology(Sequencer, Topologies[i], i ? SequencerTopologyFlags_Last : 0, &Id);
        if (SUCCEEDED(hr))
            hr = IMFSequencerSource_QueryInterface(Sequencer, &IID_IMFMediaSource, (void **)&Playlist);
        if (SUCCEEDED(hr))
            hr = IMFMediaSource_CreatePresentationDescriptor(Playlist, &Presentation);
        if (SUCCEEDED(hr))
            hr = GetSequencedTopology(Sequencer, Presentation, &First);
    }
    else if (SUCCEEDED(hr))
    {
        First = Topologies[0];
        IMFTopology_AddRef(First);
    }
    if (SUCCEEDED(hr))
        hr = MFCreateMediaSession(NULL, &Session);
    ok(hr == S_OK, "%s: preparing returned 0x%lx\n", Test->Name, hr);

    if (SUCCEEDED(hr))
    {
        hr = IMFMediaSession_SetTopology(Session, 0, First);
        ok(hr == S_OK, "%s: SetTopology returned 0x%lx\n", Test->Name, hr);
        PlayBoth(Test, Session, Sources, Topologies[1], Sequencer);
        IMFMediaSession_Close(Session);
        Sleep(200);
        IMFMediaSession_Shutdown(Session);
        IMFMediaSession_Release(Session);
    }

    if (First)
        IMFTopology_Release(First);
    if (Presentation)
        IMFPresentationDescriptor_Release(Presentation);
    if (NextPresentation)
        IMFPresentationDescriptor_Release(NextPresentation);
    NextPresentation = NULL;
    if (Playlist)
    {
        IMFMediaSource_Shutdown(Playlist);
        IMFMediaSource_Release(Playlist);
    }
    if (Sequencer)
        IMFSequencerSource_Release(Sequencer);

    /* The session may still be letting go of the sources and the sink. */
    Sleep(100);
    for (i = 0; i < ARRAYSIZE(Sources); i++)
    {
        if (Topologies[i])
            IMFTopology_Release(Topologies[i]);
        if (Types[i])
            IMFMediaType_Release(Types[i]);
        FreeSource(&Sources[i]);
    }
    if (Activate)
        IMFActivate_Release(Activate);
    ResetTransforms(FALSE);
    if (Renderer)
    {
        IMFActivate_ShutdownObject(Renderer);
        IMFActivate_Release(Renderer);
    }
    MediaSink_SetPresentationClock(&MediaSink, NULL);
    if (CurrentType)
        IMFMediaType_Release(CurrentType);
    CurrentType = NULL;
    if (SinkQueue)
    {
        IMFMediaEventQueue_Shutdown(SinkQueue);
        IMFMediaEventQueue_Release(SinkQueue);
        SinkQueue = NULL;
    }
}

static const NEXT_TEST Tests[] =
{
    { "queued, same type",     SAMPLE_RATE, FALSE, FALSE, FALSE, FALSE, "11111111E" },
    { "queued, other type",    OTHER_RATE,  FALSE, FALSE, FALSE, FALSE, "11111111E" },
    { "queued, started",       SAMPLE_RATE, FALSE, FALSE, FALSE, TRUE,  "11111111EE" },
    { "queued, started other", OTHER_RATE,  FALSE, FALSE, FALSE, TRUE,  "11111111EE" },
    { "playlist, same type",   SAMPLE_RATE, FALSE, TRUE,  FALSE, FALSE, "11111111Ea222E" },
    { "playlist, other type",  OTHER_RATE,  FALSE, TRUE,  FALSE, FALSE, "11111111Eb222E" },
    { "paused, same type",     SAMPLE_RATE, TRUE,  TRUE,  FALSE, FALSE, "11111111Ea222E" },
    { "paused, other type",    OTHER_RATE,  TRUE,  TRUE,  FALSE, FALSE, "11111111Eb222E" },
    { "transform, same type",  SAMPLE_RATE, FALSE, TRUE,  FALSE, FALSE, "11111111Ea222E", SHARED_TRANSFORM, 3 },
    { "activate, same type",   SAMPLE_RATE, FALSE, TRUE,  FALSE, FALSE, "11111111Ea222E", SHARED_ACTIVATE,  3 },
    { "strict, same type",     SAMPLE_RATE, FALSE, TRUE,  FALSE, FALSE, "11111111Ea222E", STRICT_ACTIVATE,  3 },
    { "optional, same type",   SAMPLE_RATE, FALSE, TRUE,  FALSE, FALSE, "11111111Ea222E", STRICT_OPTIONAL,  3 },
    /* The transform goes on with its type behind a converter. An optional one is left out. */
    { "activate, other type",  OTHER_RATE,  FALSE, TRUE,  FALSE, FALSE, "11111111Ea222E", SHARED_ACTIVATE,  4 },
    { "strict, other type",    OTHER_RATE,  FALSE, TRUE,  FALSE, FALSE, "11111111Ea222E", STRICT_ACTIVATE,  4 },
    { "optional, other type",  OTHER_RATE,  FALSE, TRUE,  FALSE, FALSE, "11111111Eb222E", STRICT_OPTIONAL,  2 },
    { "renderer, same type",   SAMPLE_RATE, FALSE, TRUE,  TRUE },
    { "renderer, other type",  OTHER_RATE,  FALSE, TRUE,  TRUE },
    { "renderer, paused",      SAMPLE_RATE, TRUE,  TRUE,  TRUE },
};

START_TEST(NextTopology)
{
    HRESULT hr;
    UINT i;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    ok(hr == S_OK, "MFStartup returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;

    InitializeCriticalSection(&Lock);
    InitializeCriticalSection(&TransformLock);
    for (i = 0; i < ARRAYSIZE(Tests); i++)
        TestNext(&Tests[i]);
    DeleteCriticalSection(&TransformLock);
    DeleteCriticalSection(&Lock);

    MFShutdown();
    CoUninitialize();
}
