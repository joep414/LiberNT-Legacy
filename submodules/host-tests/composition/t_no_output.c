/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Without a Direct3D output the compositor stays off until the display changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include "base/system/dwm/composethread.c"
typedef struct _IRP *PIRP;
typedef struct _KDPC *PRKDPC;
typedef struct _KTIMER *PKTIMER;
#include <hostrt.h>

enum { MaxRuns = 16 };

static BOOL Stop, Start;
static HANDLE StopEvent = &Stop, StartEvent = &Start;
static DWM_COMPOSE_RESULT Results[MaxRuns];
static int Runs, ChangeInRun, StopInRun, TimedWaits, EndlessWaits, ChangesWhileWaiting, StopInTimedWait;
static DWORD Delays[MaxRuns];

DWM_COMPOSE_RESULT
DwmComposeRun(HANDLE Event)
{
    HOST_CHECK(Event == StopEvent);
    ++Runs;
    if (Runs == ChangeInRun)
        Start = TRUE;
    if (Runs == StopInRun || Runs == MaxRuns)
        Stop = TRUE;
    return Results[Runs - 1];
}

BOOL WINAPI
ResetEvent(HANDLE Event)
{
    HOST_CHECK(Event == StartEvent);
    Start = FALSE;
    return TRUE;
}

DWORD WINAPI
WaitForMultipleObjects(DWORD Count, const HANDLE *Handles, BOOL WaitAll, DWORD Timeout)
{
    DWORD Index;

    HOST_CHECK(!WaitAll);
    for (;;)
    {
        for (Index = 0; Index < Count; ++Index)
        {
            if (*(BOOL *)Handles[Index])
                return WAIT_OBJECT_0 + Index;
        }
        if (Timeout == 0)
            return WAIT_TIMEOUT;
        if (Timeout != INFINITE)
        {
            if (TimedWaits < MaxRuns)
                Delays[TimedWaits] = Timeout;
            if (++TimedWaits != StopInTimedWait)
                return WAIT_TIMEOUT;
            Stop = TRUE;
            continue;
        }
        ++EndlessWaits;
        if (EndlessWaits <= ChangesWhileWaiting)
            Start = TRUE;
        else
            Stop = TRUE;
    }
}

DWORD WINAPI
WaitForSingleObject(HANDLE Handle, DWORD Timeout)
{
    return WaitForMultipleObjects(1, &Handle, FALSE, Timeout);
}

static void
Prepare(DWM_COMPOSE_RESULT Result)
{
    int i;

    Stop = FALSE;
    Start = TRUE;
    Runs = ChangeInRun = StopInRun = TimedWaits = EndlessWaits = ChangesWhileWaiting = StopInTimedWait = 0;
    for (i = 0; i < MaxRuns; ++i)
        Results[i] = Result;
}

static void
Check(const char *Name, int ExpectedRuns, int ExpectedTimed, int ExpectedEndless)
{
    DwmComposeUntilStopped(StopEvent, StartEvent);
    printf("%s: %d runs, %d timed waits, %d endless waits\n", Name, Runs, TimedWaits, EndlessWaits);
    HOST_CHECK(Runs == ExpectedRuns);
    HOST_CHECK(TimedWaits == ExpectedTimed);
    HOST_CHECK(EndlessWaits == ExpectedEndless);
}

int
main(void)
{
    Prepare(DWM_COMPOSE_NO_OUTPUT);
    Check("no output", 1, 0, 1);

    Prepare(DWM_COMPOSE_NO_OUTPUT);
    ChangesWhileWaiting = 2;
    Check("two display changes", 3, 0, 3);

    Prepare(DWM_COMPOSE_NO_OUTPUT);
    ChangeInRun = 1;
    Check("display change during the check", 2, 0, 1);

    Prepare(DWM_COMPOSE_NO_OUTPUT);
    ChangeInRun = StopInRun = 1;
    Check("stop and display change together", 1, 0, 0);

    Prepare(DWM_COMPOSE_NO_OUTPUT);
    ChangesWhileWaiting = 1;
    Results[1] = DWM_COMPOSE_ENDED;
    Check("output arrives", 2, 0, 1);

    Prepare(DWM_COMPOSE_FAILED);
    StopInTimedWait = 3;
    Check("failing output", 3, 3, 0);
    HOST_CHECK(Delays[0] == 200 && Delays[1] == 400 && Delays[2] == 800);

    Prepare(DWM_COMPOSE_DETACHED);
    Results[2] = DWM_COMPOSE_ENDED;
    Check("detached", 3, 0, 0);

    Prepare(DWM_COMPOSE_ENDED);
    Check("ended", 1, 0, 0);

    return HOST_CHECK_DONE();
}
