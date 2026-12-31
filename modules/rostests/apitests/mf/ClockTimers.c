/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the timers of a presentation clock that is paused, stopped or started again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>

#define MS 10000

typedef enum { CLOCK_NEW, CLOCK_RUNNING, CLOCK_PAUSED, CLOCK_STOPPED } CLOCK_SETUP;
typedef enum { DO_NOTHING, DO_STOP, DO_PAUSE, DO_START, DO_RESUME, DO_PAUSE_RESUME, DO_PAUSE_START, DO_PAUSE_STOP } CLOCK_ACTION;
typedef enum { FIRES, FIRES_ORPHANED, FIRES_NOT } CLOCK_RESULT;

static HANDLE Fired;
static HRESULT FiredStatus;

static HRESULT WINAPI Callback_QueryInterface(IMFAsyncCallback *Iface, REFIID riid, void **Object)
{
    *Object = IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IMFAsyncCallback) ? Iface : NULL;
    return *Object ? S_OK : E_NOINTERFACE;
}

static ULONG WINAPI Callback_AddRef(IMFAsyncCallback *Iface)
{
    return 2;
}

static ULONG WINAPI Callback_Release(IMFAsyncCallback *Iface)
{
    return 1;
}

static HRESULT WINAPI Callback_GetParameters(IMFAsyncCallback *Iface, DWORD *Flags, DWORD *Queue)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Callback_Invoke(IMFAsyncCallback *Iface, IMFAsyncResult *Result)
{
    FiredStatus = IMFAsyncResult_GetStatus(Result);
    SetEvent(Fired);
    return S_OK;
}

static IMFAsyncCallbackVtbl CallbackVtbl =
{
    Callback_QueryInterface,
    Callback_AddRef,
    Callback_Release,
    Callback_GetParameters,
    Callback_Invoke
};
static IMFAsyncCallback Callback = { &CallbackVtbl };

static void TestTimer(CLOCK_SETUP Setup, DWORD Flags, LONGLONG Time, HRESULT SetResult, CLOCK_ACTION Action,
                      CLOCK_RESULT Expected)
{
    IMFPresentationTimeSource *Source;
    IMFPresentationClock *Clock;
    IUnknown *Key = NULL;
    IMFTimer *Timer;
    HRESULT hr;
    DWORD Wait;

    winetest_push_context("clock %d, flags %lu, time %d ms, action %d", Setup, Flags, (int)(Time / MS), Action);
    hr = MFCreatePresentationClock(&Clock);
    ok_hex(hr, S_OK);
    hr = MFCreateSystemTimeSource(&Source);
    ok_hex(hr, S_OK);
    hr = IMFPresentationClock_SetTimeSource(Clock, Source);
    ok_hex(hr, S_OK);
    hr = IMFPresentationClock_QueryInterface(Clock, &IID_IMFTimer, (void **)&Timer);
    ok_hex(hr, S_OK);

    if (Setup != CLOCK_NEW)
        IMFPresentationClock_Start(Clock, 0);
    if (Setup == CLOCK_PAUSED)
        IMFPresentationClock_Pause(Clock);
    if (Setup == CLOCK_STOPPED)
        IMFPresentationClock_Stop(Clock);

    ResetEvent(Fired);
    FiredStatus = E_FAIL;
    hr = IMFTimer_SetTimer(Timer, Flags, Time, &Callback, NULL, &Key);
    ok_hex(hr, SetResult);
    ok(Key != NULL, "No key to cancel the timer\n");

    if (Action != DO_NOTHING)
        ok(WaitForSingleObject(Fired, 0) == WAIT_TIMEOUT, "The timer fired too early\n");
    switch (Action)
    {
        case DO_NOTHING: hr = S_OK; break;
        case DO_STOP: hr = IMFPresentationClock_Stop(Clock); break;
        case DO_PAUSE: hr = IMFPresentationClock_Pause(Clock); break;
        case DO_START: hr = IMFPresentationClock_Start(Clock, 0); break;
        case DO_RESUME: hr = IMFPresentationClock_Start(Clock, PRESENTATION_CURRENT_POSITION); break;
        case DO_PAUSE_RESUME:
            IMFPresentationClock_Pause(Clock);
            hr = IMFPresentationClock_Start(Clock, PRESENTATION_CURRENT_POSITION);
            break;
        case DO_PAUSE_START:
            IMFPresentationClock_Pause(Clock);
            hr = IMFPresentationClock_Start(Clock, 0);
            break;
        case DO_PAUSE_STOP:
            IMFPresentationClock_Pause(Clock);
            hr = IMFPresentationClock_Stop(Clock);
            break;
    }
    ok_hex(hr, S_OK);

    Wait = WaitForSingleObject(Fired, Expected == FIRES_NOT ? 500 : 5000);
    ok(Wait == (Expected == FIRES_NOT ? WAIT_TIMEOUT : WAIT_OBJECT_0), "Got %#lx\n", Wait);
    if (Wait == WAIT_OBJECT_0)
        ok_hex(FiredStatus, Expected == FIRES_ORPHANED ? MF_E_TIMER_ORPHANED : S_OK);

    /* It fires once only. */
    if (Expected != FIRES_NOT)
        ok(WaitForSingleObject(Fired, 50) == WAIT_TIMEOUT, "The timer fired again\n");
    if (Key)
    {
        hr = IMFTimer_CancelTimer(Timer, Key);
        ok_hex(hr, S_OK);
        IUnknown_Release(Key);
    }
    IMFPresentationClock_Stop(Clock);
    IMFTimer_Release(Timer);
    IMFPresentationTimeSource_Release(Source);
    IMFPresentationClock_Release(Clock);
    winetest_pop_context();
}

START_TEST(ClockTimers)
{
    static const LONGLONG Times[] = { 300 * MS, 60000 * MS };
    CLOCK_SETUP Setup;
    UINT Index;
    DWORD Flags;
    HRESULT hr;

    hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    ok_hex(hr, S_OK);
    Fired = CreateEventW(NULL, FALSE, FALSE, NULL);

    for (Setup = CLOCK_NEW; Setup <= CLOCK_STOPPED; Setup++)
    {
        /* Nothing to wait for: the state of the clock does not matter. */
        TestTimer(Setup, MFTIMER_RELATIVE, 0, S_OK, DO_NOTHING, FIRES);
        if (Setup == CLOCK_RUNNING)
            continue;
        TestTimer(Setup, 0, 0, Setup == CLOCK_STOPPED ? MF_S_CLOCK_STOPPED : S_OK, DO_NOTHING, FIRES_NOT);
        TestTimer(Setup, 0, 0, Setup == CLOCK_STOPPED ? MF_S_CLOCK_STOPPED : S_OK, DO_START, FIRES_ORPHANED);
    }

    for (Index = 0; Index < ARRAYSIZE(Times); Index++)
    {
        for (Flags = 0; Flags <= MFTIMER_RELATIVE; Flags++)
        {
            CLOCK_RESULT InTime = Index ? FIRES_NOT : FIRES;

            TestTimer(CLOCK_RUNNING, Flags, Times[Index], S_OK, DO_NOTHING, InTime);
            TestTimer(CLOCK_RUNNING, Flags, Times[Index], S_OK, DO_RESUME, InTime);
            TestTimer(CLOCK_RUNNING, Flags, Times[Index], S_OK, DO_PAUSE_RESUME, InTime);
            TestTimer(CLOCK_RUNNING, Flags, Times[Index], S_OK, DO_PAUSE, FIRES_NOT);
            TestTimer(CLOCK_RUNNING, Flags, Times[Index], S_OK, DO_STOP, FIRES_ORPHANED);
            TestTimer(CLOCK_RUNNING, Flags, Times[Index], S_OK, DO_START, FIRES_ORPHANED);
            TestTimer(CLOCK_RUNNING, Flags, Times[Index], S_OK, DO_PAUSE_START, FIRES_ORPHANED);
            TestTimer(CLOCK_RUNNING, Flags, Times[Index], S_OK, DO_PAUSE_STOP, FIRES_ORPHANED);
            TestTimer(CLOCK_PAUSED, Flags, Times[Index], S_OK, DO_RESUME, InTime);
            TestTimer(CLOCK_PAUSED, Flags, Times[Index], S_OK, DO_STOP, FIRES_ORPHANED);
        }
    }

    CloseHandle(Fired);
    MFShutdown();
}
