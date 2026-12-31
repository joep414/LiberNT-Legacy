/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A simulated sound source for media session tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define SAMPLE_RATE 44100
#define SAMPLE_FRAMES 4410
#define SAMPLE_BYTES (SAMPLE_FRAMES * 2)
#define SAMPLE_TIME 1000000
#define NO_TICK 0

typedef struct
{
    IMFMediaSource Source;
    IMFMediaStream Stream;
    IMFMediaEventQueue *SourceQueue;
    IMFMediaEventQueue *StreamQueue;
    IMFPresentationDescriptor *Presentation;
    IMFStreamDescriptor *Descriptor;
    UINT Samples;
    UINT Sent;
    BOOL Announced;
    BOOL StreamEnded;
    BOOL PresentationEnded;
    DWORD StreamEndTick;
    /* Every byte of the samples has this value. */
    BYTE Fill;
} TEST_SOURCE;

static const GUID NoGuid;

static TEST_SOURCE *FromStream(IMFMediaStream *Iface)
{
    return CONTAINING_RECORD(Iface, TEST_SOURCE, Stream);
}

static TEST_SOURCE *FromSource(IMFMediaSource *Iface)
{
    return CONTAINING_RECORD(Iface, TEST_SOURCE, Source);
}

/* The source lives as long as the test, so nothing here counts references. */

static HRESULT WINAPI Stream_QueryInterface(IMFMediaStream *Iface, REFIID riid, void **Object)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IMFMediaEventGenerator)
        || IsEqualIID(riid, &IID_IMFMediaStream))
    {
        *Object = Iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Stream_AddRef(IMFMediaStream *Iface)
{
    return 2;
}

static ULONG WINAPI Stream_Release(IMFMediaStream *Iface)
{
    return 1;
}

static HRESULT WINAPI Stream_GetEvent(IMFMediaStream *Iface, DWORD Flags, IMFMediaEvent **Event)
{
    return IMFMediaEventQueue_GetEvent(FromStream(Iface)->StreamQueue, Flags, Event);
}

static HRESULT WINAPI Stream_BeginGetEvent(IMFMediaStream *Iface, IMFAsyncCallback *Callback, IUnknown *State)
{
    return IMFMediaEventQueue_BeginGetEvent(FromStream(Iface)->StreamQueue, Callback, State);
}

static HRESULT WINAPI Stream_EndGetEvent(IMFMediaStream *Iface, IMFAsyncResult *Result, IMFMediaEvent **Event)
{
    return IMFMediaEventQueue_EndGetEvent(FromStream(Iface)->StreamQueue, Result, Event);
}

static HRESULT WINAPI Stream_QueueEvent(IMFMediaStream *Iface, MediaEventType Type, REFGUID Extended, HRESULT Status,
                                        const PROPVARIANT *Value)
{
    return IMFMediaEventQueue_QueueEventParamVar(FromStream(Iface)->StreamQueue, Type, Extended, Status, Value);
}

static HRESULT WINAPI Stream_GetMediaSource(IMFMediaStream *Iface, IMFMediaSource **Source)
{
    *Source = &FromStream(Iface)->Source;
    return S_OK;
}

static HRESULT WINAPI Stream_GetStreamDescriptor(IMFMediaStream *Iface, IMFStreamDescriptor **Descriptor)
{
    *Descriptor = FromStream(Iface)->Descriptor;
    IMFStreamDescriptor_AddRef(*Descriptor);
    return S_OK;
}

static HRESULT CreateSoundSample(UINT Index, BYTE Fill, IUnknown *Token, IMFSample **Sample)
{
    IMFMediaBuffer *Buffer;
    BYTE *Data;
    HRESULT hr;

    hr = MFCreateSample(Sample);
    if (FAILED(hr))
        return hr;
    hr = MFCreateMemoryBuffer(SAMPLE_BYTES, &Buffer);
    if (FAILED(hr))
    {
        IMFSample_Release(*Sample);
        return hr;
    }

    if (SUCCEEDED(IMFMediaBuffer_Lock(Buffer, &Data, NULL, NULL)))
    {
        FillMemory(Data, SAMPLE_BYTES, Fill);
        IMFMediaBuffer_Unlock(Buffer);
    }
    IMFMediaBuffer_SetCurrentLength(Buffer, SAMPLE_BYTES);
    IMFSample_AddBuffer(*Sample, Buffer);
    IMFMediaBuffer_Release(Buffer);
    IMFSample_SetSampleTime(*Sample, (LONGLONG)Index * SAMPLE_TIME);
    IMFSample_SetSampleDuration(*Sample, SAMPLE_TIME);
    if (Token)
        IMFSample_SetUnknown(*Sample, &MFSampleExtension_Token, Token);
    return S_OK;
}

static HRESULT WINAPI Stream_RequestSample(IMFMediaStream *Iface, IUnknown *Token)
{
    TEST_SOURCE *This = FromStream(Iface);
    IMFSample *Sample;
    HRESULT hr;

    if (This->StreamEnded)
        return MF_E_END_OF_STREAM;

    if (This->Sent == This->Samples)
    {
        This->StreamEnded = TRUE;
        hr = IMFMediaEventQueue_QueueEventParamVar(This->StreamQueue, MEEndOfStream, &NoGuid, S_OK, NULL);
        This->StreamEndTick = max(GetTickCount(), 1);
        return hr;
    }

    hr = CreateSoundSample(This->Sent, This->Fill, Token, &Sample);
    if (FAILED(hr))
        return hr;
    This->Sent++;
    hr = IMFMediaEventQueue_QueueEventParamUnk(This->StreamQueue, MEMediaSample, &NoGuid, S_OK, (IUnknown *)Sample);
    IMFSample_Release(Sample);
    return hr;
}

static IMFMediaStreamVtbl StreamVtbl =
{
    Stream_QueryInterface,
    Stream_AddRef,
    Stream_Release,
    Stream_GetEvent,
    Stream_BeginGetEvent,
    Stream_EndGetEvent,
    Stream_QueueEvent,
    Stream_GetMediaSource,
    Stream_GetStreamDescriptor,
    Stream_RequestSample,
};

static HRESULT WINAPI Source_QueryInterface(IMFMediaSource *Iface, REFIID riid, void **Object)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IMFMediaEventGenerator)
        || IsEqualIID(riid, &IID_IMFMediaSource))
    {
        *Object = Iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Source_AddRef(IMFMediaSource *Iface)
{
    return 2;
}

static ULONG WINAPI Source_Release(IMFMediaSource *Iface)
{
    return 1;
}

static HRESULT WINAPI Source_GetEvent(IMFMediaSource *Iface, DWORD Flags, IMFMediaEvent **Event)
{
    return IMFMediaEventQueue_GetEvent(FromSource(Iface)->SourceQueue, Flags, Event);
}

static HRESULT WINAPI Source_BeginGetEvent(IMFMediaSource *Iface, IMFAsyncCallback *Callback, IUnknown *State)
{
    return IMFMediaEventQueue_BeginGetEvent(FromSource(Iface)->SourceQueue, Callback, State);
}

static HRESULT WINAPI Source_EndGetEvent(IMFMediaSource *Iface, IMFAsyncResult *Result, IMFMediaEvent **Event)
{
    return IMFMediaEventQueue_EndGetEvent(FromSource(Iface)->SourceQueue, Result, Event);
}

static HRESULT WINAPI Source_QueueEvent(IMFMediaSource *Iface, MediaEventType Type, REFGUID Extended, HRESULT Status,
                                        const PROPVARIANT *Value)
{
    return IMFMediaEventQueue_QueueEventParamVar(FromSource(Iface)->SourceQueue, Type, Extended, Status, Value);
}

static HRESULT WINAPI Source_GetCharacteristics(IMFMediaSource *Iface, DWORD *Characteristics)
{
    *Characteristics = MFMEDIASOURCE_CAN_PAUSE | MFMEDIASOURCE_CAN_SEEK;
    return S_OK;
}

static HRESULT WINAPI Source_CreatePresentationDescriptor(IMFMediaSource *Iface, IMFPresentationDescriptor **Descriptor)
{
    return IMFPresentationDescriptor_Clone(FromSource(Iface)->Presentation, Descriptor);
}

static HRESULT WINAPI Source_Start(IMFMediaSource *Iface, IMFPresentationDescriptor *Descriptor, const GUID *Format,
                                   const PROPVARIANT *Position)
{
    TEST_SOURCE *This = FromSource(Iface);

    if (Position->vt == VT_I8)
    {
        This->Sent = (UINT)(Position->hVal.QuadPart / SAMPLE_TIME);
        This->StreamEnded = FALSE;
        This->PresentationEnded = FALSE;
        This->StreamEndTick = NO_TICK;
    }

    IMFMediaEventQueue_QueueEventParamUnk(This->SourceQueue, This->Announced ? MEUpdatedStream : MENewStream, &NoGuid,
                                          S_OK, (IUnknown *)&This->Stream);
    This->Announced = TRUE;
    IMFMediaEventQueue_QueueEventParamVar(This->SourceQueue, MESourceStarted, &NoGuid, S_OK, Position);
    IMFMediaEventQueue_QueueEventParamVar(This->StreamQueue, MEStreamStarted, &NoGuid, S_OK, Position);

    /* A source that goes on from its end says so again. */
    if (This->StreamEnded)
        IMFMediaEventQueue_QueueEventParamVar(This->StreamQueue, MEEndOfStream, &NoGuid, S_OK, NULL);
    if (This->PresentationEnded)
        IMFMediaEventQueue_QueueEventParamVar(This->SourceQueue, MEEndOfPresentation, &NoGuid, S_OK, NULL);
    return S_OK;
}

static HRESULT WINAPI Source_Stop(IMFMediaSource *Iface)
{
    TEST_SOURCE *This = FromSource(Iface);

    IMFMediaEventQueue_QueueEventParamVar(This->SourceQueue, MESourceStopped, &NoGuid, S_OK, NULL);
    return IMFMediaEventQueue_QueueEventParamVar(This->StreamQueue, MEStreamStopped, &NoGuid, S_OK, NULL);
}

static HRESULT WINAPI Source_Pause(IMFMediaSource *Iface)
{
    TEST_SOURCE *This = FromSource(Iface);

    IMFMediaEventQueue_QueueEventParamVar(This->SourceQueue, MESourcePaused, &NoGuid, S_OK, NULL);
    return IMFMediaEventQueue_QueueEventParamVar(This->StreamQueue, MEStreamPaused, &NoGuid, S_OK, NULL);
}

static HRESULT WINAPI Source_Shutdown(IMFMediaSource *Iface)
{
    return S_OK;
}

static IMFMediaSourceVtbl SourceVtbl =
{
    Source_QueryInterface,
    Source_AddRef,
    Source_Release,
    Source_GetEvent,
    Source_BeginGetEvent,
    Source_EndGetEvent,
    Source_QueueEvent,
    Source_GetCharacteristics,
    Source_CreatePresentationDescriptor,
    Source_Start,
    Source_Stop,
    Source_Pause,
    Source_Shutdown,
};

static IMFMediaType *CreateType(UINT32 Rate)
{
    IMFMediaType *Type;

    if (FAILED(MFCreateMediaType(&Type)))
        return NULL;
    IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, 1);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Rate);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BLOCK_ALIGNMENT, 2);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, Rate * 2);
    IMFMediaType_SetUINT32(Type, &MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
    return Type;
}

static HRESULT CreateSource(TEST_SOURCE *This, IMFMediaType *Type, UINT Samples)
{
    IMFMediaTypeHandler *Handler;
    HRESULT hr;

    ZeroMemory(This, sizeof(*This));
    This->Source.lpVtbl = &SourceVtbl;
    This->Stream.lpVtbl = &StreamVtbl;
    This->Samples = Samples;

    hr = MFCreateEventQueue(&This->SourceQueue);
    if (SUCCEEDED(hr))
        hr = MFCreateEventQueue(&This->StreamQueue);
    if (SUCCEEDED(hr))
        hr = MFCreateStreamDescriptor(1, 1, &Type, &This->Descriptor);
    if (SUCCEEDED(hr))
        hr = IMFStreamDescriptor_GetMediaTypeHandler(This->Descriptor, &Handler);
    if (SUCCEEDED(hr))
    {
        hr = IMFMediaTypeHandler_SetCurrentMediaType(Handler, Type);
        IMFMediaTypeHandler_Release(Handler);
    }
    if (SUCCEEDED(hr))
        hr = MFCreatePresentationDescriptor(1, &This->Descriptor, &This->Presentation);
    if (SUCCEEDED(hr))
        hr = IMFPresentationDescriptor_SelectStream(This->Presentation, 0);
    if (SUCCEEDED(hr))
        hr = IMFPresentationDescriptor_SetUINT64(This->Presentation, &MF_PD_DURATION, (UINT64)Samples * SAMPLE_TIME);
    return hr;
}

static void FreeSource(TEST_SOURCE *This)
{
    if (This->SourceQueue)
    {
        IMFMediaEventQueue_Shutdown(This->SourceQueue);
        IMFMediaEventQueue_Release(This->SourceQueue);
    }
    if (This->StreamQueue)
    {
        IMFMediaEventQueue_Shutdown(This->StreamQueue);
        IMFMediaEventQueue_Release(This->StreamQueue);
    }
    if (This->Presentation)
        IMFPresentationDescriptor_Release(This->Presentation);
    if (This->Descriptor)
        IMFStreamDescriptor_Release(This->Descriptor);
}

static HRESULT CreateTopology(TEST_SOURCE *Source, IUnknown *Sink, IMFTopology **Topology)
{
    IMFTopologyNode *SourceNode = NULL, *SinkNode = NULL;
    HRESULT hr;

    hr = MFCreateTopology(Topology);
    if (FAILED(hr))
        return hr;

    hr = MFCreateTopologyNode(MF_TOPOLOGY_SOURCESTREAM_NODE, &SourceNode);
    if (SUCCEEDED(hr))
        hr = MFCreateTopologyNode(MF_TOPOLOGY_OUTPUT_NODE, &SinkNode);
    if (SUCCEEDED(hr))
    {
        IMFTopologyNode_SetUnknown(SourceNode, &MF_TOPONODE_SOURCE, (IUnknown *)&Source->Source);
        IMFTopologyNode_SetUnknown(SourceNode, &MF_TOPONODE_PRESENTATION_DESCRIPTOR, (IUnknown *)Source->Presentation);
        IMFTopologyNode_SetUnknown(SourceNode, &MF_TOPONODE_STREAM_DESCRIPTOR, (IUnknown *)Source->Descriptor);
        IMFTopologyNode_SetObject(SinkNode, Sink);
        IMFTopology_AddNode(*Topology, SourceNode);
        IMFTopology_AddNode(*Topology, SinkNode);
        hr = IMFTopologyNode_ConnectOutput(SourceNode, 0, SinkNode, 0);
    }

    if (SourceNode)
        IMFTopologyNode_Release(SourceNode);
    if (SinkNode)
        IMFTopologyNode_Release(SinkNode);
    if (FAILED(hr))
        IMFTopology_Release(*Topology);
    return hr;
}
