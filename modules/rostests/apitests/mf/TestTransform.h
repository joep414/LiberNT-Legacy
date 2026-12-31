/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A transform that hands its samples on, and the activation object for it, for media session tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

HRESULT WINAPI MFCreateTransformActivate(IMFActivate **Activate);

#define MAX_TRANSFORMS 4

typedef struct
{
    IMFTransform Iface;
    IMFMediaType *Input;
    IMFMediaType *Output;
    IMFSample *Held;
    BOOL Processing;
} TEST_TRANSFORM;

/* What the transforms and the activation object were asked, two characters each: a letter and the transform. */
static CHAR TransformLog[512];
static LONG TransformLogLength;

static TEST_TRANSFORM Transforms[MAX_TRANSFORMS];
static UINT TransformCount;
static TEST_TRANSFORM *ActiveTransform;
/* The transforms take no other type while they have work to do. */
static BOOL StrictTransforms;
static CRITICAL_SECTION TransformLock;

static TEST_TRANSFORM *FromTransform(IMFTransform *Iface)
{
    return CONTAINING_RECORD(Iface, TEST_TRANSFORM, Iface);
}

static void AddTransformCall(CHAR Letter, TEST_TRANSFORM *This)
{
    LONG Index = InterlockedExchangeAdd(&TransformLogLength, 2);

    if (Index + 2 < (LONG)ARRAYSIZE(TransformLog))
    {
        TransformLog[Index] = Letter;
        TransformLog[Index + 1] = This ? '0' + (CHAR)(This - Transforms) : '-';
    }
}

static void SetTransformType(IMFMediaType **Slot, IMFMediaType *Type)
{
    IMFMediaType *Old;

    if (Type)
        IMFMediaType_AddRef(Type);
    EnterCriticalSection(&TransformLock);
    Old = *Slot;
    *Slot = Type;
    LeaveCriticalSection(&TransformLock);
    if (Old)
        IMFMediaType_Release(Old);
}

static HRESULT GetTransformType(IMFMediaType **Slot, IMFMediaType **Type, HRESULT Missing)
{
    EnterCriticalSection(&TransformLock);
    *Type = *Slot;
    if (*Type)
        IMFMediaType_AddRef(*Type);
    LeaveCriticalSection(&TransformLock);
    return *Type ? S_OK : Missing;
}

static HRESULT WINAPI Transform_QueryInterface(IMFTransform *Iface, REFIID riid, void **Object)
{
    BOOL Known = IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IMFTransform);

    *Object = Known ? Iface : NULL;
    return Known ? S_OK : E_NOINTERFACE;
}

static ULONG WINAPI Transform_AddRef(IMFTransform *Iface)
{
    return 2;
}

static ULONG WINAPI Transform_Release(IMFTransform *Iface)
{
    return 1;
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
    ZeroMemory(Info, sizeof(*Info));
    return S_OK;
}

static HRESULT WINAPI Transform_GetOutputStreamInfo(IMFTransform *Iface, DWORD Id, MFT_OUTPUT_STREAM_INFO *Info)
{
    ZeroMemory(Info, sizeof(*Info));
    Info->dwFlags = MFT_OUTPUT_STREAM_PROVIDES_SAMPLES;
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
    return MF_E_NO_MORE_TYPES;
}

static HRESULT WINAPI Transform_GetOutputAvailableType(IMFTransform *Iface, DWORD Id, DWORD Index, IMFMediaType **Type)
{
    if (Index)
        return MF_E_NO_MORE_TYPES;
    return GetTransformType(&FromTransform(Iface)->Input, Type, MF_E_TRANSFORM_TYPE_NOT_SET);
}

static HRESULT SetStreamType(TEST_TRANSFORM *This, IMFMediaType **Slot, IMFMediaType *Type, DWORD Flags, CHAR Letter)
{
    if (StrictTransforms && This->Processing)
    {
        AddTransformCall((CHAR)toupper(Letter), This);
        return MF_E_TRANSFORM_CANNOT_CHANGE_MEDIATYPE_WHILE_PROCESSING;
    }
    if (!(Flags & MFT_SET_TYPE_TEST_ONLY))
    {
        AddTransformCall(Letter, This);
        SetTransformType(Slot, Type);
    }
    return S_OK;
}

static HRESULT WINAPI Transform_SetInputType(IMFTransform *Iface, DWORD Id, IMFMediaType *Type, DWORD Flags)
{
    return SetStreamType(FromTransform(Iface), &FromTransform(Iface)->Input, Type, Flags, 'i');
}

static HRESULT WINAPI Transform_SetOutputType(IMFTransform *Iface, DWORD Id, IMFMediaType *Type, DWORD Flags)
{
    if (!FromTransform(Iface)->Input)
        return MF_E_TRANSFORM_TYPE_NOT_SET;
    return SetStreamType(FromTransform(Iface), &FromTransform(Iface)->Output, Type, Flags, 'o');
}

static HRESULT WINAPI Transform_GetInputCurrentType(IMFTransform *Iface, DWORD Id, IMFMediaType **Type)
{
    return GetTransformType(&FromTransform(Iface)->Input, Type, MF_E_TRANSFORM_TYPE_NOT_SET);
}

static HRESULT WINAPI Transform_GetOutputCurrentType(IMFTransform *Iface, DWORD Id, IMFMediaType **Type)
{
    return GetTransformType(&FromTransform(Iface)->Output, Type, MF_E_TRANSFORM_TYPE_NOT_SET);
}

static HRESULT WINAPI Transform_GetInputStatus(IMFTransform *Iface, DWORD Id, DWORD *Flags)
{
    *Flags = FromTransform(Iface)->Held ? 0 : MFT_INPUT_STATUS_ACCEPT_DATA;
    return S_OK;
}

static HRESULT WINAPI Transform_GetOutputStatus(IMFTransform *Iface, DWORD *Flags)
{
    *Flags = FromTransform(Iface)->Held ? MFT_OUTPUT_STATUS_SAMPLE_READY : 0;
    return S_OK;
}

static HRESULT WINAPI Transform_SetOutputBounds(IMFTransform *Iface, LONGLONG Lower, LONGLONG Upper)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Transform_ProcessEvent(IMFTransform *Iface, DWORD Id, IMFMediaEvent *Event)
{
    return E_NOTIMPL;
}

static void DropHeldSample(TEST_TRANSFORM *This)
{
    if (This->Held)
        IMFSample_Release(This->Held);
    This->Held = NULL;
}

static HRESULT WINAPI Transform_ProcessMessage(IMFTransform *Iface, MFT_MESSAGE_TYPE Message, ULONG_PTR Param)
{
    TEST_TRANSFORM *This = FromTransform(Iface);

    switch (Message)
    {
        case MFT_MESSAGE_NOTIFY_BEGIN_STREAMING:
            AddTransformCall('b', This);
            break;
        case MFT_MESSAGE_NOTIFY_END_STREAMING:
            AddTransformCall('e', This);
            This->Processing = FALSE;
            break;
        case MFT_MESSAGE_COMMAND_FLUSH:
            AddTransformCall('f', This);
            DropHeldSample(This);
            This->Processing = FALSE;
            break;
        case MFT_MESSAGE_COMMAND_DRAIN:
            AddTransformCall('d', This);
            break;
        default:
            break;
    }
    return S_OK;
}

static HRESULT WINAPI Transform_ProcessInput(IMFTransform *Iface, DWORD Id, IMFSample *Sample, DWORD Flags)
{
    TEST_TRANSFORM *This = FromTransform(Iface);

    if (!This->Input || !This->Output)
        return MF_E_TRANSFORM_TYPE_NOT_SET;
    if (This->Held)
        return MF_E_NOTACCEPTING;
    This->Processing = TRUE;
    IMFSample_AddRef(Sample);
    This->Held = Sample;
    return S_OK;
}

static HRESULT WINAPI Transform_ProcessOutput(IMFTransform *Iface, DWORD Flags, DWORD Count,
                                              MFT_OUTPUT_DATA_BUFFER *Buffers, DWORD *Status)
{
    TEST_TRANSFORM *This = FromTransform(Iface);

    *Status = 0;
    if (!This->Held)
        return MF_E_TRANSFORM_NEED_MORE_INPUT;
    Buffers[0].pSample = This->Held;
    Buffers[0].dwStatus = 0;
    This->Held = NULL;
    return S_OK;
}

static IMFTransformVtbl TransformVtbl =
{
    Transform_QueryInterface,
    Transform_AddRef,
    Transform_Release,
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
    Transform_ProcessOutput,
};

static HRESULT WINAPI Activate_ActivateObject(IMFActivate *Iface, REFIID riid, void **Object)
{
    if (!ActiveTransform)
    {
        if (TransformCount == MAX_TRANSFORMS)
            return E_OUTOFMEMORY;
        ActiveTransform = &Transforms[TransformCount++];
        ActiveTransform->Iface.lpVtbl = &TransformVtbl;
    }
    AddTransformCall('A', ActiveTransform);
    return Transform_QueryInterface(&ActiveTransform->Iface, riid, Object);
}

static HRESULT WINAPI Activate_ShutdownObject(IMFActivate *Iface)
{
    AddTransformCall('H', ActiveTransform);
    ActiveTransform = NULL;
    return S_OK;
}

static HRESULT WINAPI Activate_DetachObject(IMFActivate *Iface)
{
    AddTransformCall('D', ActiveTransform);
    ActiveTransform = NULL;
    return S_OK;
}

/* An activation object of the system in all but what it activates. */
static HRESULT CreateTestActivate(IMFActivate **Activate)
{
    /* The system keeps methods of its own behind those of the interface. */
    static union
    {
        IMFActivateVtbl Vtbl;
        void *Methods[64];
    } Copy;
    HRESULT hr;

    hr = MFCreateTransformActivate(Activate);
    if (FAILED(hr))
        return hr;
    CopyMemory(Copy.Methods, (*Activate)->lpVtbl, sizeof(Copy.Methods));
    Copy.Vtbl.ActivateObject = Activate_ActivateObject;
    Copy.Vtbl.ShutdownObject = Activate_ShutdownObject;
    Copy.Vtbl.DetachObject = Activate_DetachObject;
    (*Activate)->lpVtbl = &Copy.Vtbl;
    return S_OK;
}

static void ResetTransforms(BOOL Strict)
{
    UINT i;

    for (i = 0; i < TransformCount; i++)
    {
        DropHeldSample(&Transforms[i]);
        SetTransformType(&Transforms[i].Input, NULL);
        SetTransformType(&Transforms[i].Output, NULL);
        Transforms[i].Processing = FALSE;
    }
    TransformCount = 0;
    ActiveTransform = NULL;
    StrictTransforms = Strict;
    ZeroMemory(TransformLog, sizeof(TransformLog));
    TransformLogLength = 0;
}
