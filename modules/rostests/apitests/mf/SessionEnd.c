/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how a media session ends when the source reports its end early, late or while paused
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include "TestSource.h"

/* What the session is told to do, before or after it has reported the end of the presentation. */
typedef enum { DO_NOTHING, PAUSE_BEFORE_END, PAUSE_AFTER_END, RATE_AFTER_END, START_AFTER_END, SEEK_AFTER_END, STOP_AFTER_END } END_ACTION;

typedef struct
{
    const char *Name;
    /* What the source delivers before its stream ends. */
    UINT Samples;
    /* How long after the end of the stream the source reports the end of the presentation, in milliseconds. */
    UINT Delay;
    END_ACTION Action;
    BOOL ClockedSink;
    /* The order of the events, see GetEventLetter(). NULL if either end may come first. */
    const char *Expected;
} END_TEST;

static LONG GrabbedSamples;

static HRESULT WINAPI Grabber_QueryInterface(IMFSampleGrabberSinkCallback *Iface, REFIID riid, void **Object)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IMFClockStateSink)
        || IsEqualIID(riid, &IID_IMFSampleGrabberSinkCallback))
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
    InterlockedIncrement(&GrabbedSamples);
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

static IMFSampleGrabberSinkCallback GrabberCallback = { &GrabberVtbl };

/* Returns the letter of an event that belongs to the order under test, or 0. */
static CHAR GetEventLetter(IMFMediaEvent *Event)
{
    MediaEventType Type = MEUnknown;
    UINT32 Status = 0;

    IMFMediaEvent_GetType(Event, &Type);
    switch (Type)
    {
        case MESessionStarted:
            return 'S';
        case MESessionPaused:
            return 'P';
        case MEEndOfPresentation:
            return 'E';
        case MESessionEnded:
            return 'D';
        case MESessionStopped:
            return 'X';
        case MEError:
            return '!';
        case MESessionTopologyStatus:
            IMFMediaEvent_GetUINT32(Event, &MF_EVENT_TOPOLOGY_STATUS, &Status);
            return Status == MF_TOPOSTATUS_ENDED ? 'T' : 0;
        default:
            return 0;
    }
}

static HRESULT SetSessionRate(IMFMediaSession *Session, float Rate)
{
    IMFRateControl *Control;
    HRESULT hr;

    hr = MFGetService((IUnknown *)Session, &MF_RATE_CONTROL_SERVICE, &IID_IMFRateControl, (void **)&Control);
    if (FAILED(hr))
        return hr;
    hr = IMFRateControl_SetRate(Control, FALSE, Rate);
    IMFRateControl_Release(Control);
    return hr;
}

static void DoAction(const END_TEST *Test, IMFMediaSession *Session)
{
    PROPVARIANT Position;
    HRESULT hr;

    PropVariantInit(&Position);
    switch (Test->Action)
    {
        case PAUSE_BEFORE_END:
        case PAUSE_AFTER_END:
            hr = IMFMediaSession_Pause(Session);
            break;
        case RATE_AFTER_END:
            hr = SetSessionRate(Session, 1.0f);
            break;
        case START_AFTER_END:
            hr = IMFMediaSession_Start(Session, &NoGuid, &Position);
            break;
        case SEEK_AFTER_END:
            Position.vt = VT_I8;
            Position.hVal.QuadPart = 3 * SAMPLE_TIME;
            hr = IMFMediaSession_Start(Session, &NoGuid, &Position);
            break;
        case STOP_AFTER_END:
            hr = IMFMediaSession_Stop(Session);
            break;
        default:
            return;
    }
    ok(hr == S_OK, "%s: action %d returned 0x%lx\n", Test->Name, Test->Action, hr);
}

static void PlayToEnd(const END_TEST *Test, IMFMediaSession *Session, TEST_SOURCE *Source)
{
    BOOL ActionDone = Test->Action == DO_NOTHING, Resumed = FALSE;
    DWORD Begin = GetTickCount(), ResumeTick = NO_TICK, StreamEndTick;
    CHAR Events[32] = "", Letter;
    IMFMediaEvent *Event;
    PROPVARIANT Start;
    HRESULT hr, Status;
    UINT Count = 0;

    PropVariantInit(&Start);
    hr = IMFMediaSession_Start(Session, &NoGuid, &Start);
    ok(hr == S_OK, "%s: Start returned 0x%lx\n", Test->Name, hr);

    while (GetTickCount() - Begin < 5000 && !strpbrk(Events, "DX") && Count < ARRAYSIZE(Events) - 1)
    {
        while (IMFMediaSession_GetEvent(Session, MF_EVENT_FLAG_NO_WAIT, &Event) == S_OK)
        {
            Letter = GetEventLetter(Event);
            Status = E_FAIL;
            IMFMediaEvent_GetStatus(Event, &Status);
            if (Letter && Count < ARRAYSIZE(Events) - 1)
            {
                ok(Status == S_OK, "%s: event %c has status 0x%lx\n", Test->Name, Letter, Status);
                Events[Count++] = Letter;
                Events[Count] = 0;
            }
            IMFMediaEvent_Release(Event);
        }

        StreamEndTick = Source->StreamEndTick;
        /* Leave the sinks that take samples at once the time to take them all. */
        if (!ActionDone && (Test->Action == PAUSE_BEFORE_END
                            ? StreamEndTick && GetTickCount() - StreamEndTick >= 200 : strchr(Events, 'E') != NULL))
        {
            DoAction(Test, Session);
            ActionDone = TRUE;
        }

        if (!Source->PresentationEnded && StreamEndTick && GetTickCount() - StreamEndTick >= Test->Delay)
        {
            Source->PresentationEnded = TRUE;
            IMFMediaEventQueue_QueueEventParamVar(Source->SourceQueue, MEEndOfPresentation, &NoGuid, S_OK, NULL);
        }

        if (!Resumed && strchr(Events, 'P') && Source->PresentationEnded)
        {
            if (!ResumeTick)
                ResumeTick = GetTickCount() + 300;
            if ((LONG)(GetTickCount() - ResumeTick) >= 0)
            {
                hr = IMFMediaSession_Start(Session, &NoGuid, &Start);
                ok(hr == S_OK, "%s: second Start returned 0x%lx\n", Test->Name, hr);
                Resumed = TRUE;
            }
        }

        Sleep(1);
    }

    if (Test->Expected)
        ok(strcmp(Events, Test->Expected) == 0, "%s: got events %s, expected %s\n", Test->Name, Events, Test->Expected);
    else
        ok(strcmp(Events, "STED") == 0 || strcmp(Events, "SETD") == 0, "%s: got events %s\n", Test->Name, Events);
    if (Test->Action != SEEK_AFTER_END && Test->Action != STOP_AFTER_END)
        ok(GrabbedSamples == (LONG)Test->Samples, "%s: got %ld samples\n", Test->Name, GrabbedSamples);
}

static void TestEnd(const END_TEST *Test)
{
    IMFMediaSession *Session = NULL;
    IMFTopology *Topology = NULL;
    IMFActivate *Sink = NULL;
    TEST_SOURCE Source;
    IMFMediaType *Type;
    HRESULT hr;

    GrabbedSamples = 0;
    Type = CreateType(SAMPLE_RATE);
    if (!Type)
    {
        skip("No media type\n");
        return;
    }

    hr = CreateSource(&Source, Type, Test->Samples);
    if (SUCCEEDED(hr))
        hr = MFCreateSampleGrabberSinkActivate(Type, &GrabberCallback, &Sink);
    if (SUCCEEDED(hr) && !Test->ClockedSink)
        hr = IMFActivate_SetUINT32(Sink, &MF_SAMPLEGRABBERSINK_IGNORE_CLOCK, TRUE);
    if (SUCCEEDED(hr))
        hr = CreateTopology(&Source, (IUnknown *)Sink, &Topology);
    if (SUCCEEDED(hr))
        hr = MFCreateMediaSession(NULL, &Session);
    ok(hr == S_OK, "%s: preparing returned 0x%lx\n", Test->Name, hr);

    if (SUCCEEDED(hr))
    {
        hr = IMFMediaSession_SetTopology(Session, 0, Topology);
        ok(hr == S_OK, "%s: SetTopology returned 0x%lx\n", Test->Name, hr);
        PlayToEnd(Test, Session, &Source);
        IMFMediaSession_Close(Session);
        Sleep(100);
        IMFMediaSession_Shutdown(Session);
        IMFMediaSession_Release(Session);
    }

    if (Topology)
        IMFTopology_Release(Topology);
    if (Sink)
    {
        IMFActivate_ShutdownObject(Sink);
        IMFActivate_Release(Sink);
    }
    IMFMediaType_Release(Type);
    /* The session may still be letting go of the source. */
    Sleep(100);
    FreeSource(&Source);
}

static const END_TEST Tests[] =
{
    { "at once",                   5, 100, DO_NOTHING,       FALSE, "STED" },
    { "late",                      5, 400, DO_NOTHING,       FALSE, "STED" },
    { "late, clocked",             5, 900, DO_NOTHING,       TRUE,  "STED" },
    { "at once, clocked",          9, 0,   DO_NOTHING,       TRUE,  "SETD" },
    { "one sample",                1, 100, DO_NOTHING,       FALSE, "STED" },
    { "one sample, clocked",       1, 200, DO_NOTHING,       TRUE,  "STED" },
    { "no samples",                0, 100, DO_NOTHING,       FALSE, "STED" },
    /* The sinks and the source finish at about the same time. */
    { "no delay",                  5, 0,   DO_NOTHING,       FALSE, NULL   },
    { "no samples, no delay",      0, 0,   DO_NOTHING,       FALSE, NULL   },
    { "paused before the end",     5, 600, PAUSE_BEFORE_END, FALSE, "STPESETD" },
    { "paused, clocked",           9, 300, PAUSE_BEFORE_END, TRUE,  "SPESETD" },
    { "paused after the end",      9, 0,   PAUSE_AFTER_END,  TRUE,  "SEPSETD" },
    { "rate change after the end", 9, 0,   RATE_AFTER_END,   TRUE,  "SETD" },
    { "start after the end",       9, 0,   START_AFTER_END,  TRUE,  "SESETD" },
    { "seek after the end",        9, 0,   SEEK_AFTER_END,   TRUE,  "SESETD" },
    { "stop after the end",        9, 0,   STOP_AFTER_END,   TRUE,  "SEX" },
};

START_TEST(SessionEnd)
{
    HRESULT hr;
    UINT i;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    ok(hr == S_OK, "MFStartup returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
        TestEnd(&Tests[i]);

    MFShutdown();
    CoUninitialize();
}
