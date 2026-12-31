/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A running program sees a wave device that arrives after winmm listed the devices
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

/* The host C library has its own sockets */
#define _WINSOCKAPI_
#define _WINSOCK2API_
#include "dll/win32/winmm/waveform.c"

#define CHECK_MSG(e, ...) do { Checks++; if (!(e)) { Failures++; printf("line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define CHECK(e) CHECK_MSG(e, "check failed: %s", #e)

typedef struct _ENDPOINT
{
    IMMDevice Device;
    IPropertyStore Store;
    WCHAR Id[16];
    WCHAR Name[16];
    EDataFlow Flow;
} ENDPOINT;

typedef struct _COLLECTION
{
    IMMDeviceCollection Collection;
    EDataFlow Flow;
} COLLECTION;

static int Checks, Failures, LiveIds, Locked;
static BOOL Started, FailEnumeration, Deleted;
static IMMNotificationClient *Client;
static ENDPOINT Endpoints[80];
static UINT EndpointCount;
static ENDPOINT *Defaults[2][ERole_enum_count];
static BOOL ArrivalPending;

static ENDPOINT *AddEndpoint(EDataFlow Flow, char Letter);

int ros_dbg_log(enum __wine_debug_class cls, struct __wine_debug_channel *ch, const char *file, const char *func,
                const int line, const char *format, ...) { return 0; }
const char *wine_dbgstr_wn(const WCHAR *String, int Count) { return ""; }
DWORD WINAPI GetLastError(VOID) { return 0; }
HRESULT WINAPI CoInitialize(LPVOID Reserved) { return S_OK; }
VOID WINAPI CoUninitialize(VOID) { }
HRESULT WINAPI CoCreateGuid(GUID *Guid) { memset(Guid, 0, sizeof(*Guid)); return S_OK; }
VOID WINAPI CoTaskMemFree(LPVOID Memory) { if (Memory) LiveIds--; free(Memory); }
UINT WINMM_CheckCallback(DWORD_PTR Callback, DWORD Flags, BOOL Mixer) { return MMSYSERR_NOERROR; }
HRESULT WINAPI PropVariantClear(PROPVARIANT *Value) { return S_OK; }
int WINAPI lstrlenW(LPCWSTR String) { int Length = 0; while (String[Length]) Length++; return Length; }
int WINAPI lstrcmpiW(LPCWSTR A, LPCWSTR B) { while (*A && *A == *B) A++, B++; return *A - *B; }

LPWSTR WINAPI lstrcpynW(LPWSTR Target, LPCWSTR Source, int Size)
{
    int i;

    for (i = 0; i < Size - 1 && Source[i]; i++)
        Target[i] = Source[i];
    Target[i] = 0;
    return Target;
}

BOOL WINAPI InitializeCriticalSectionEx(LPCRITICAL_SECTION Lock, DWORD Spin, DWORD Flags)
{
    memset(Lock, 0, sizeof(*Lock));
    Lock->DebugInfo = calloc(1, sizeof(*Lock->DebugInfo));
    return TRUE;
}

VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Lock) { }
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Lock) { Locked++; }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Lock) { Locked--; }

BOOL WINAPI InitOnceExecuteOnce(PINIT_ONCE Once, PINIT_ONCE_FN Function, PVOID Parameter, LPVOID *Context)
{
    if (!Started)
        Started = Function(Once, Parameter, Context);
    return Started;
}

static ULONG WINAPI AddRef(IUnknown *This) { return 2; }
static ULONG WINAPI Release(IUnknown *This) { return 1; }

static HRESULT WINAPI StoreGetValue(IPropertyStore *This, REFPROPERTYKEY Key, PROPVARIANT *Value)
{
    Value->vt = VT_LPWSTR;
    Value->pwszVal = CONTAINING_RECORD(This, ENDPOINT, Store)->Name;
    return S_OK;
}

static IPropertyStoreVtbl StoreVtbl = { .AddRef = (void *)AddRef, .Release = (void *)Release, .GetValue = StoreGetValue };

static HRESULT WINAPI DeviceOpenPropertyStore(IMMDevice *This, DWORD Access, IPropertyStore **Store)
{
    *Store = &CONTAINING_RECORD(This, ENDPOINT, Device)->Store;
    return S_OK;
}

static HRESULT WINAPI DeviceGetId(IMMDevice *This, WCHAR **Id)
{
    *Id = malloc(sizeof(Endpoints[0].Id));
    memcpy(*Id, CONTAINING_RECORD(This, ENDPOINT, Device)->Id, sizeof(Endpoints[0].Id));
    LiveIds++;
    return S_OK;
}

static IMMDeviceVtbl DeviceVtbl = { .AddRef = (void *)AddRef, .Release = (void *)Release,
                                    .OpenPropertyStore = DeviceOpenPropertyStore, .GetId = DeviceGetId };

static HRESULT WINAPI CollectionItem(IMMDeviceCollection *This, UINT Index, IMMDevice **Device)
{
    UINT i;

    for (i = 0; i < EndpointCount; i++)
    {
        if (Endpoints[i].Flow != CONTAINING_RECORD(This, COLLECTION, Collection)->Flow || Index--)
            continue;
        *Device = &Endpoints[i].Device;
        return S_OK;
    }
    return E_INVALIDARG;
}

static HRESULT WINAPI CollectionGetCount(IMMDeviceCollection *This, UINT *Count)
{
    UINT i;

    for (i = *Count = 0; i < EndpointCount; i++)
        *Count += Endpoints[i].Flow == CONTAINING_RECORD(This, COLLECTION, Collection)->Flow;
    if (ArrivalPending)
    {
        ArrivalPending = FALSE;
        IMMNotificationClient_OnDeviceAdded(Client, AddEndpoint(eRender, 'B')->Id);
    }
    return S_OK;
}

static IMMDeviceCollectionVtbl CollectionVtbl = { .AddRef = (void *)AddRef, .Release = (void *)Release,
                                                  .GetCount = CollectionGetCount, .Item = CollectionItem };
static COLLECTION Collections[2] = { { { &CollectionVtbl }, eRender }, { { &CollectionVtbl }, eCapture } };

static HRESULT WINAPI EnumAudioEndpoints(IMMDeviceEnumerator *This, EDataFlow Flow, DWORD States, IMMDeviceCollection **Result)
{
    CHECK(States == DEVICE_STATE_ACTIVE);
    CHECK_MSG(!Locked, "the devices were listed while a lock was held");
    *Result = &Collections[Flow].Collection;
    return FailEnumeration ? E_FAIL : S_OK;
}

static HRESULT WINAPI GetDefaultAudioEndpoint(IMMDeviceEnumerator *This, EDataFlow Flow, ERole Role, IMMDevice **Device)
{
    if (!Defaults[Flow][Role])
        return E_FAIL;
    *Device = &Defaults[Flow][Role]->Device;
    return S_OK;
}

static HRESULT WINAPI RegisterClient(IMMDeviceEnumerator *This, IMMNotificationClient *NewClient)
{
    Client = NewClient;
    return S_OK;
}

static HRESULT WINAPI UnregisterClient(IMMDeviceEnumerator *This, IMMNotificationClient *OldClient)
{
    CHECK_MSG(!Deleted || LiveIds, "the devices were freed while winmm still got notices");
    Client = NULL;
    return S_OK;
}

static IMMDeviceEnumeratorVtbl EnumeratorVtbl =
{
    .AddRef = (void *)AddRef, .Release = (void *)Release, .EnumAudioEndpoints = EnumAudioEndpoints,
    .GetDefaultAudioEndpoint = GetDefaultAudioEndpoint, .RegisterEndpointNotificationCallback = RegisterClient,
    .UnregisterEndpointNotificationCallback = UnregisterClient
};
static IMMDeviceEnumerator Enumerator = { &EnumeratorVtbl };

HRESULT WINAPI CoCreateInstance(REFCLSID Class, LPUNKNOWN Outer, DWORD Context, REFIID Iid, LPVOID *Object)
{
    *Object = &Enumerator;
    return S_OK;
}

static ENDPOINT *AddEndpoint(EDataFlow Flow, char Letter)
{
    ENDPOINT *Endpoint = &Endpoints[EndpointCount++];

    Endpoint->Device.lpVtbl = &DeviceVtbl;
    Endpoint->Store.lpVtbl = &StoreVtbl;
    Endpoint->Id[0] = '#';
    Endpoint->Id[1] = Endpoint->Name[0] = Letter;
    Endpoint->Flow = Flow;
    return Endpoint;
}

static VOID SetDefault(ENDPOINT *Endpoint)
{
    Defaults[Endpoint->Flow][eConsole] = Defaults[Endpoint->Flow][eCommunications] = Endpoint;
    IMMNotificationClient_OnDefaultDeviceChanged(Client, Endpoint->Flow, eConsole, Endpoint->Id);
}

static char OutputName(UINT Index)
{
    WAVEOUTCAPSW Caps;

    return waveOutGetDevCapsW(Index, &Caps, sizeof(Caps)) == MMSYSERR_NOERROR ? (char)Caps.szPname[0] : 0;
}

static VOID TestDriverInstalled(VOID)
{
    ENDPOINT *First, *Second;
    DWORD Voice, Flags;
    HMIXER Mixer;
    UINT Id;

    CHECK(waveOutGetNumDevs() == 0 && waveInGetNumDevs() == 0);
    First = AddEndpoint(eRender, 'A');
    Defaults[eRender][eConsole] = Defaults[eRender][eCommunications] = First;
    IMMNotificationClient_OnDeviceAdded(Client, First->Id);
    CHECK_MSG(waveOutGetNumDevs() == 1, "%u outputs after a driver was installed", waveOutGetNumDevs());
    CHECK(OutputName(0) == 'A' && waveInGetNumDevs() == 0);
    CHECK(waveOutMessage((HWAVEOUT)(UINT_PTR)WAVE_MAPPER, DRVM_MAPPER_CONSOLEVOICECOM_GET, (DWORD_PTR)&Voice,
                         (DWORD_PTR)&Flags) == MMSYSERR_NOERROR && Voice == 0);
    SetDefault(First);
    IMMNotificationClient_OnDeviceStateChanged(Client, First->Id, DEVICE_STATE_ACTIVE);
    CHECK_MSG(waveOutGetNumDevs() == 1, "one output was listed %u times", waveOutGetNumDevs());
    CHECK_MSG(LiveIds == 1, "%d ids are kept for one device", LiveIds);
    if (Failures)
        return;

    CHECK(mixerOpen(&Mixer, 0, 0, 0, 0) == MMSYSERR_NOERROR);
    Second = AddEndpoint(eRender, 'B');
    IMMNotificationClient_OnDeviceStateChanged(Client, Second->Id, DEVICE_STATE_ACTIVE);
    CHECK(waveOutGetNumDevs() == 2 && OutputName(0) == 'A' && OutputName(1) == 'B');
    SetDefault(Second);
    CHECK(waveOutGetNumDevs() == 2 && OutputName(0) == 'B' && OutputName(1) == 'A');
    CHECK_MSG(mixerGetID((HMIXEROBJ)Mixer, &Id, MIXER_OBJECTF_HMIXER) == MMSYSERR_NOERROR && Id == 1,
              "an open mixer moved to another device");

    AddEndpoint(eCapture, 'C');
    IMMNotificationClient_OnDeviceAdded(Client, Endpoints[2].Id);
    CHECK(waveInGetNumDevs() == 1 && waveOutGetNumDevs() == 2);
    CHECK(!Locked);
}

static VOID TestArrivesDuringStartup(VOID)
{
    AddEndpoint(eRender, 'A');
    ArrivalPending = TRUE;
    CHECK_MSG(waveOutGetNumDevs() == 2, "%u outputs, one of two arrived during startup", waveOutGetNumDevs());
    CHECK(LiveIds == 2 && !Locked);
}

static VOID TestNothingNew(VOID)
{
    AddEndpoint(eRender, 'A');
    CHECK(waveOutGetNumDevs() == 1);
    IMMNotificationClient_OnDeviceStateChanged(Client, Endpoints[0].Id, DEVICE_STATE_UNPLUGGED);
    CHECK(waveOutGetNumDevs() == 1);
    AddEndpoint(eRender, 'B');
    FailEnumeration = TRUE;
    IMMNotificationClient_OnDeviceAdded(Client, Endpoints[1].Id);
    CHECK(waveOutGetNumDevs() == 1 && LiveIds == 1 && !Locked);
}

static VOID TestTooMany(VOID)
{
    UINT i;

    CHECK(waveOutGetNumDevs() == 0);
    for (i = 0; i < 70; i++)
        AddEndpoint(eRender, (char)('0' + i));
    IMMNotificationClient_OnDeviceAdded(Client, Endpoints[0].Id);
    CHECK_MSG(waveOutGetNumDevs() == MAPPER_INDEX, "%u outputs, a handle has room for %u", waveOutGetNumDevs(), MAPPER_INDEX);
    CHECK(LiveIds == MAPPER_INDEX);
}

static VOID TestUnload(VOID)
{
    AddEndpoint(eRender, 'A');
    CHECK(waveOutGetNumDevs() == 1);
    AddEndpoint(eRender, 'B');
    AddEndpoint(eCapture, 'C');
    IMMNotificationClient_OnDeviceAdded(Client, Endpoints[1].Id);
    CHECK(waveOutGetNumDevs() == 2 && waveInGetNumDevs() == 1);
    Deleted = TRUE;
    WINMM_DeleteWaveform();
    CHECK_MSG(!LiveIds && !Client, "%d ids were left", LiveIds);
}

int main(void)
{
    static VOID (*const Tests[])(VOID) = { TestDriverInstalled, TestArrivesDuringStartup, TestNothingNew, TestTooMany, TestUnload };
    int Status, Failed = 0;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        fflush(stdout);
        if (!fork())
        {
            Tests[i]();
            printf("part %u: %d checks, %d failures\n", i, Checks, Failures);
            fflush(stdout);
            _exit(Failures != 0);
        }
        wait(&Status);
        if (!WIFEXITED(Status) || WEXITSTATUS(Status))
        {
            printf("part %u failed, status %x\n", i, Status);
            Failed++;
        }
    }
    return Failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
