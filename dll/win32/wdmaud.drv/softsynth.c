/*
 * PROJECT:     LiberNT Multimedia Driver for Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The software synthesizer as a MIDI output device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include "wdmaud.h"
#include <objbase.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include "synthqueue.h"

/* How far the sound is behind the events, which is also what a slow machine may lag without a gap */
#define LATENCY_FRAMES (SYNTH_RATE / 20)
#define QUIET_FRAMES   (2 * SYNTH_RATE)
#define STALL_TIME     2000
#define RETRY_TIME     1000

/* A larger bank of the user is read as it is played */
#define PRELOAD_LIMIT (16 * 1024 * 1024)

typedef struct _SYNTH_DEVICE
{
    MIDIOPENDESC Open;
    DWORD Flags;
    PVOID View;
    SIZE_T ViewSize;
    HANDLE Loader;
    volatile int StopLoader;
    SOUNDFONT Font;
    LARGE_INTEGER Frequency;
    LARGE_INTEGER Origin;
    HANDLE Thread;
    HANDLE Event;

    /* With the lock */
    CRITICAL_SECTION Lock;
    CONDITION_VARIABLE Room;
    SYNTH_QUEUE Incoming;
    BYTE RunningStatus;
    BOOL Idle;
    BOOL Release;
    BOOL Stop;

    /* Of the thread */
    SYNTH Synth;
    SYNTH_QUEUE Pending;
    IAudioClient *Client;
    IAudioRenderClient *Render;
    UINT32 Latency;
    UINT32 Position;
    UINT32 QuietFrames;
    DWORD FailureTime;
    BOOL Failed;
} SYNTH_DEVICE, *PSYNTH_DEVICE;

static INIT_ONCE PresentOnce = INIT_ONCE_STATIC_INIT;
static BOOL Present;

/* A process has one device open at most, and its volume outlives that */
static SYNTH_DEVICE *volatile Owner;
static volatile LONG DeviceVolume = 0xFFFF;

/* Path 0 is the choice of the user, path 1 the bank of the system */
static
BOOL
BankPath(
    _In_ UINT Index,
    _Out_writes_(MAX_PATH) PWSTR Path)
{
    static const WCHAR Name[] = L"\\media\\gm.sf2";
    DWORD Size = MAX_PATH * sizeof(WCHAR);
    UINT Length;

    if (Index == 0)
    {
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\DirectMusic", L"GMFilePath", RRF_RT_REG_SZ, NULL, Path, &Size) != ERROR_SUCCESS)
            return FALSE;
        Length = lstrlenW(Path);
        return Length > 4 && lstrcmpiW(Path + Length - 4, L".sf2") == 0;
    }
    Length = GetSystemWindowsDirectoryW(Path, MAX_PATH);
    if (Length == 0 || Length + _countof(Name) > MAX_PATH)
        return FALSE;
    lstrcpyW(Path + Length, Name);
    return TRUE;
}

static
BOOL
CALLBACK
FindBank(
    _Inout_ PINIT_ONCE Once,
    _Inout_opt_ PVOID Parameter,
    _Outptr_opt_result_maybenull_ PVOID *Context)
{
    WCHAR Path[MAX_PATH];
    UINT i;

    for (i = 0; i < 2 && !Present; i++)
        Present = BankPath(i, Path) && GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
    return TRUE;
}

/* A device keeps its number, so this does not change in a process */
BOOL
SoftSynthPresent(VOID)
{
    InitOnceExecuteOnce(&PresentOnce, FindBank, NULL, NULL);
    return Present;
}

static
BOOL
LoadBank(
    _Inout_ PSYNTH_DEVICE Device)
{
    WCHAR Path[MAX_PATH];
    LARGE_INTEGER Size;
    HANDLE File, Section;
    UINT i;

    for (i = 0; i < 2; i++)
    {
        if (!BankPath(i, Path))
            continue;
        File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File == INVALID_HANDLE_VALUE)
            continue;
        Section = NULL;
        if (GetFileSizeEx(File, &Size) && Size.QuadPart < MAXLONG)
            Section = CreateFileMappingW(File, NULL, PAGE_READONLY, 0, 0, NULL);
        CloseHandle(File);
        if (Section == NULL)
            continue;
        Device->View = MapViewOfFile(Section, FILE_MAP_READ, 0, 0, 0);
        CloseHandle(Section);
        if (Device->View == NULL)
            continue;
        Device->ViewSize = (SIZE_T)Size.QuadPart;
        if (SoundFontOpen(&Device->Font, Device->View, Device->ViewSize))
            return TRUE;
        UnmapViewOfFile(Device->View);
        Device->View = NULL;
    }
    return FALSE;
}

static
DWORD
WINAPI
LoaderThread(
    _In_ PVOID Parameter)
{
    PSYNTH_DEVICE Device = Parameter;

    SoundFontPreload(Device->View, Device->ViewSize, &Device->StopLoader);
    return 0;
}

/* The time in frames */
static
UINT32
Now(
    _In_ const SYNTH_DEVICE *Device)
{
    LARGE_INTEGER Counter;
    ULONGLONG Elapsed;

    QueryPerformanceCounter(&Counter);
    Elapsed = Counter.QuadPart - Device->Origin.QuadPart;
    return (UINT32)(Elapsed / Device->Frequency.QuadPart * SYNTH_RATE + Elapsed % Device->Frequency.QuadPart * SYNTH_RATE / Device->Frequency.QuadPart);
}

static
VOID
StopAudio(
    _Inout_ PSYNTH_DEVICE Device)
{
    if (Device->Client != NULL)
        IAudioClient_Stop(Device->Client);
    if (Device->Render != NULL)
        IAudioRenderClient_Release(Device->Render);
    if (Device->Client != NULL)
        IAudioClient_Release(Device->Client);
    Device->Render = NULL;
    Device->Client = NULL;
}

/* Fills the buffer up to the latency */
static
HRESULT
WriteAudio(
    _Inout_ PSYNTH_DEVICE Device)
{
    UINT32 Padding, Count;
    BYTE *Data;
    HRESULT Result;
    BOOL Quiet;

    Result = IAudioClient_GetCurrentPadding(Device->Client, &Padding);
    if (FAILED(Result) || Padding >= Device->Latency)
        return Result;
    Count = Device->Latency - Padding;
    Result = IAudioRenderClient_GetBuffer(Device->Render, Count, &Data);
    if (FAILED(Result))
        return Result;
    Quiet = Device->Pending.Count == 0 && Device->Synth.VoiceCount == 0;
    if (Quiet)
    {
        Device->QuietFrames += Count;
        Device->Position += Count;
    }
    else
    {
        Device->QuietFrames = 0;
        SynthQueueRender(&Device->Pending, &Device->Synth, &Device->Position, 2 * LATENCY_FRAMES, (INT16 *)Data, Count);
    }
    return IAudioRenderClient_ReleaseBuffer(Device->Render, Count, Quiet ? AUDCLNT_BUFFERFLAGS_SILENT : 0);
}

static
HRESULT
StartAudio(
    _Inout_ PSYNTH_DEVICE Device)
{
    WAVEFORMATEX Format;
    IMMDeviceEnumerator *Enumerator;
    IMMDevice *Endpoint = NULL;
    HRESULT Result;

    Format.wFormatTag = WAVE_FORMAT_PCM;
    Format.nChannels = 2;
    Format.nSamplesPerSec = SYNTH_RATE;
    Format.wBitsPerSample = 16;
    Format.nBlockAlign = 4;
    Format.nAvgBytesPerSec = 4 * SYNTH_RATE;
    Format.cbSize = 0;

    Result = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (PVOID *)&Enumerator);
    if (FAILED(Result))
        return Result;
    Result = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eMultimedia, &Endpoint);
    IMMDeviceEnumerator_Release(Enumerator);
    if (FAILED(Result))
        return Result;
    Result = IMMDevice_Activate(Endpoint, &IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (PVOID *)&Device->Client);
    IMMDevice_Release(Endpoint);
    if (SUCCEEDED(Result))
    {
        Result = IAudioClient_Initialize(Device->Client, AUDCLNT_SHAREMODE_SHARED,
                                         AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_NOPERSIST | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM,
                                         (REFERENCE_TIME)LATENCY_FRAMES * 10000000 / SYNTH_RATE + 1, 0, &Format, NULL);
    }
    if (SUCCEEDED(Result))
        Result = IAudioClient_GetBufferSize(Device->Client, &Device->Latency);
    if (SUCCEEDED(Result))
        Result = IAudioClient_SetEventHandle(Device->Client, Device->Event);
    if (SUCCEEDED(Result))
        Result = IAudioClient_GetService(Device->Client, &IID_IAudioRenderClient, (PVOID *)&Device->Render);
    if (SUCCEEDED(Result))
    {
        Device->Latency = min(Device->Latency, LATENCY_FRAMES);
        Device->QuietFrames = 0;
        Device->Position = Now(Device) - Device->Latency;
        Result = WriteAudio(Device);
    }
    if (SUCCEEDED(Result))
        Result = IAudioClient_Start(Device->Client);
    if (FAILED(Result))
        StopAudio(Device);
    return Result;
}

static
DWORD
WINAPI
SynthThread(
    _In_ PVOID Parameter)
{
    PSYNTH_DEVICE Device = Parameter;
    BOOL Stop, Release, Idle;
    LONG Volume;
    HRESULT Com;

    Com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    for (;;)
    {
        EnterCriticalSection(&Device->Lock);
        Stop = Device->Stop;
        Release = Device->Release;
        Device->Release = FALSE;
        if (Release)
        {
            SynthQueueReset(&Device->Pending);
            SynthRelease(&Device->Synth);
        }
        if (Device->Incoming.Count == SYNTH_QUEUE_SIZE)
            WakeAllConditionVariable(&Device->Room);
        SynthQueueMove(&Device->Pending, &Device->Incoming, &Device->Synth);
        assert(Device->Incoming.Count == 0);
        Idle = Device->Client == NULL && Device->Pending.Count == 0;
        Device->Idle = Idle;
        LeaveCriticalSection(&Device->Lock);
        if (Stop)
            break;
        if (Idle)
        {
            WaitForSingleObject(Device->Event, INFINITE);
            continue;
        }

        Volume = ReadNoFence(&DeviceVolume);
        SynthSetVolume(&Device->Synth, Volume + (Volume >> 15));
        if (Device->Client == NULL)
        {
            if (Device->Failed && GetTickCount() - Device->FailureTime < RETRY_TIME)
            {
                SynthQueueDiscard(&Device->Pending, &Device->Synth);
                continue;
            }
            Device->Failed = FAILED(StartAudio(Device));
            if (Device->Failed)
            {
                Device->FailureTime = GetTickCount();
                SynthQueueDiscard(&Device->Pending, &Device->Synth);
                continue;
            }
        }
        else if (FAILED(WriteAudio(Device)) || Device->QuietFrames >= QUIET_FRAMES)
        {
            StopAudio(Device);
            continue;
        }
        if (WaitForSingleObject(Device->Event, STALL_TIME) == WAIT_TIMEOUT)
            StopAudio(Device);
    }
    StopAudio(Device);
    if (SUCCEEDED(Com))
        CoUninitialize();
    return 0;
}

static
VOID
FreeDevice(
    _In_ PSYNTH_DEVICE Device)
{
    if (Device->Loader != NULL)
    {
        Device->StopLoader = TRUE;
        WaitForSingleObject(Device->Loader, INFINITE);
        CloseHandle(Device->Loader);
    }
    if (Device->Thread != NULL)
        CloseHandle(Device->Thread);
    if (Device->Event != NULL)
        CloseHandle(Device->Event);
    if (Device->View != NULL)
        UnmapViewOfFile(Device->View);
    DeleteCriticalSection(&Device->Lock);
    HeapFree(GetProcessHeap(), 0, Device);
}

static
VOID
Notify(
    _In_ const SYNTH_DEVICE *Device,
    _In_ UINT Message,
    _In_ DWORD_PTR Parameter)
{
    DriverCallback(Device->Open.dwCallback, HIWORD(Device->Flags), (HDRVR)Device->Open.hMidi, Message, Device->Open.dwInstance, Parameter, 0);
}

static
MMRESULT
OpenDevice(
    _In_ const MIDIOPENDESC *Open,
    _In_ DWORD Flags,
    _Outptr_ PSYNTH_DEVICE *NewDevice)
{
    PSYNTH_DEVICE Device;
    MMRESULT Result = MMSYSERR_NOMEM;

    Device = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Device));
    if (Device == NULL)
        return MMSYSERR_NOMEM;
    InitializeCriticalSection(&Device->Lock);
    InitializeConditionVariable(&Device->Room);
    if (InterlockedCompareExchangePointer((PVOID volatile *)&Owner, Device, NULL) != NULL)
    {
        FreeDevice(Device);
        return MMSYSERR_ALLOCATED;
    }
    Device->Open = *Open;
    Device->Flags = Flags;
    Device->Idle = TRUE;
    QueryPerformanceFrequency(&Device->Frequency);
    QueryPerformanceCounter(&Device->Origin);
    if (!LoadBank(Device))
    {
        Result = MMSYSERR_ERROR;
    }
    else
    {
        SynthInit(&Device->Synth, &Device->Font);
        Device->Event = CreateEventW(NULL, FALSE, FALSE, NULL);
        if (Device->Event != NULL)
            Device->Thread = CreateThread(NULL, 0, SynthThread, Device, 0, NULL);
    }
    if (Device->Thread == NULL)
    {
        WritePointerRelease((PVOID volatile *)&Owner, NULL);
        FreeDevice(Device);
        return Result;
    }
    SetThreadPriority(Device->Thread, THREAD_PRIORITY_HIGHEST);
    if (Device->ViewSize <= PRELOAD_LIMIT)
        Device->Loader = CreateThread(NULL, 0, LoaderThread, Device, 0, NULL);
    *NewDevice = Device;
    return MMSYSERR_NOERROR;
}

static
VOID
CloseDevice(
    _In_ PSYNTH_DEVICE Device)
{
    assert(Owner == Device);
    EnterCriticalSection(&Device->Lock);
    Device->Stop = TRUE;
    LeaveCriticalSection(&Device->Lock);
    SetEvent(Device->Event);
    WaitForSingleObject(Device->Thread, INFINITE);
    WritePointerRelease((PVOID volatile *)&Owner, NULL);
    FreeDevice(Device);
}

/* Called with the lock, which it gives up while the queue is full */
static
int
PutEvent(
    _In_ PVOID Context,
    _In_ uint32_t Event)
{
    PSYNTH_DEVICE Device = Context;

    while (!SynthQueuePut(&Device->Incoming, Event, Now(Device)))
    {
        Device->Idle = FALSE;
        SetEvent(Device->Event);
        SleepConditionVariableCS(&Device->Room, &Device->Lock, INFINITE);
    }
    return 1;
}

/* Called with the lock. The thread looks for events by itself while it plays. */
static
VOID
WakeThread(
    _Inout_ PSYNTH_DEVICE Device)
{
    if (Device->Idle && Device->Incoming.Count != 0)
    {
        Device->Idle = FALSE;
        SetEvent(Device->Event);
    }
}

static
MMRESULT
SendShort(
    _In_ PSYNTH_DEVICE Device,
    _In_ DWORD Message)
{
    BYTE Status = LOBYTE(Message);

    EnterCriticalSection(&Device->Lock);
    if (!(Status & 0x80))
    {
        Status = Device->RunningStatus;
        Message = (Message << 8) | Status;
    }
    if (Status < 0xF8)
        Device->RunningStatus = Status < 0xF0 ? Status : 0;
    if (Status != 0 && (Status < 0xF0 || Status == SYNTH_EVENT_RESET))
        PutEvent(Device, Message);
    WakeThread(Device);
    LeaveCriticalSection(&Device->Lock);
    return MMSYSERR_NOERROR;
}

static
MMRESULT
SendLong(
    _In_ PSYNTH_DEVICE Device,
    _Inout_ LPMIDIHDR Header)
{
    if (!(Header->dwFlags & MHDR_PREPARED))
        return MIDIERR_UNPREPARED;
    EnterCriticalSection(&Device->Lock);
    SynthParse((const uint8_t *)Header->lpData, Header->dwBufferLength, PutEvent, Device);
    Device->RunningStatus = 0;
    WakeThread(Device);
    LeaveCriticalSection(&Device->Lock);
    Header->dwFlags &= ~MHDR_INQUEUE;
    Header->dwFlags |= MHDR_DONE;
    Notify(Device, MOM_DONE, (DWORD_PTR)Header);
    return MMSYSERR_NOERROR;
}

static
MMRESULT
ResetDevice(
    _In_ PSYNTH_DEVICE Device)
{
    EnterCriticalSection(&Device->Lock);
    if (Device->Incoming.Count == SYNTH_QUEUE_SIZE)
        WakeAllConditionVariable(&Device->Room);
    SynthQueueReset(&Device->Incoming);
    Device->Release = TRUE;
    LeaveCriticalSection(&Device->Lock);
    return MMSYSERR_NOERROR;
}

static
MMRESULT
GetCaps(
    _Out_writes_bytes_(Size) LPMIDIOUTCAPSW Caps,
    _In_ DWORD Size)
{
    MIDIOUTCAPSW Full;

    ZeroMemory(&Full, sizeof(Full));
    Full.wMid = MM_MICROSOFT;
    Full.wPid = MM_MSFT_GENERIC_MIDISYNTH;
    Full.vDriverVersion = 0x0100;
    lstrcpyW(Full.szPname, L"Microsoft GS Wavetable Synth");
    Full.wTechnology = MOD_SWSYNTH;
    Full.wVoices = SYNTH_VOICES;
    Full.wNotes = SYNTH_VOICES;
    Full.wChannelMask = 0xFFFF;
    Full.dwSupport = MIDICAPS_VOLUME;
    CopyMemory(Caps, &Full, min(Size, sizeof(Full)));
    return MMSYSERR_NOERROR;
}

DWORD
SoftSynthMessage(
    _In_ UINT Message,
    _In_ DWORD_PTR User,
    _In_ DWORD_PTR Param1,
    _In_ DWORD_PTR Param2)
{
    PSYNTH_DEVICE Device = (PSYNTH_DEVICE)User;
    MMRESULT Result;
    LONG Volume;

    switch (Message)
    {
        case MODM_GETDEVCAPS:
            return GetCaps((LPMIDIOUTCAPSW)Param1, (DWORD)Param2);
        case MODM_OPEN:
            Result = OpenDevice((const MIDIOPENDESC *)Param1, (DWORD)Param2, &Device);
            if (Result != MMSYSERR_NOERROR)
                return Result;
            *(PSYNTH_DEVICE *)User = Device;
            Notify(Device, MOM_OPEN, 0);
            return MMSYSERR_NOERROR;
        case MODM_CLOSE:
            Notify(Device, MOM_CLOSE, 0);
            CloseDevice(Device);
            return MMSYSERR_NOERROR;
        case MODM_DATA:
            return SendShort(Device, (DWORD)Param1);
        case MODM_LONGDATA:
            return SendLong(Device, (LPMIDIHDR)Param1);
        case MODM_RESET:
            return ResetDevice(Device);

        /* These come with the number of the device too. Both sides have the volume of the left one. */
        case MODM_GETVOLUME:
            if (ReadPointerAcquire((PVOID volatile *)&Owner) == NULL)
                return MMSYSERR_NODRIVER;
            Volume = ReadNoFence(&DeviceVolume);
            *(PDWORD)Param1 = MAKELONG(Volume, Volume);
            return MMSYSERR_NOERROR;
        case MODM_SETVOLUME:
            if (ReadPointerAcquire((PVOID volatile *)&Owner) == NULL)
                return MMSYSERR_NODRIVER;
            WriteNoFence(&DeviceVolume, LOWORD(Param1));
            return MMSYSERR_NOERROR;
        default:
            return MMSYSERR_NOTSUPPORTED;
    }
}
