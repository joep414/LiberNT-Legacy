/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display driver that batches is not told to show a window move before the exposed area is painted
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/gdi/ntgdi/gdibatch.c"
#include <hostrt.h>

#define MS 10000ULL

static PDEVOBJ Device, Detached;
static SURFACE Screen, Other;
static ULONG Timers, Flushes, Locks;
static BOOL HasDetached, MoveWhileLocking;

static VOID APIENTRY SynchronizeSurface(SURFOBJ *pso, RECTL *prcl, FLONG fl)
{
    HOST_CHECK(Locks == 1);
    HOST_CHECK(prcl == NULL);
    Timers += fl == DSS_TIMER_EVENT;
    Flushes += fl == DSS_FLUSH_EVENT;
}

PPDEVOBJ NTAPI EngpGetPDEV(PUNICODE_STRING Name) { return &Device; }
PPDEVOBJ NTAPI EngpGetDetachedPDEV(VOID) { return HasDetached ? &Detached : NULL; }
VOID NTAPI PDEVOBJ_vRelease(PPDEVOBJ ppdev) { }

static VOID Lock(VOID)
{
    Locks++;
    if (MoveWhileLocking)
    {
        MoveWhileLocking = FALSE;
        HoldDriverSynchronization();
    }
}

VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Semaphore) { Lock(); }
BOOL NTAPI EngAcquireSemaphoreNoWait(HSEMAPHORE Semaphore) { Lock(); return TRUE; }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE Semaphore) { Locks--; }
VOID FASTCALL IntCompositionBatchComplete(VOID) { }

static VOID Check(ULONG WantTimers, ULONG WantFlushes, int Line)
{
    HOST_CHECK_MSG(Timers == WantTimers && Flushes == WantFlushes, "line %d: %u timers and %u flushes, not %u and %u",
                   Line, Timers, Flushes, WantTimers, WantFlushes);
    HOST_CHECK(Locks == 0);
    Timers = Flushes = 0;
}

static VOID Init(PPDEVOBJ ppdev, PSURFACE psurf)
{
    ppdev->devinfo.flGraphicsCaps2 = GCAPS2_SYNCFLUSH | GCAPS2_SYNCTIMER;
    ppdev->DriverFunctions.SynchronizeSurface = SynchronizeSurface;
    ppdev->pSurface = psurf;
    psurf->flags = HOOK_SYNCHRONIZE;
    psurf->SurfObj.hdev = (HDEV)ppdev;
}

int main(void)
{
    Init(&Device, &Screen);
    Init(&Detached, &Other);
    HostSetInterruptTime(1000 * MS);

    SynchronizeDriver(GCAPS2_SYNCTIMER);
    NtGdiFlush();
    Check(1, 1, __LINE__);

    HoldDriverSynchronization();
    SynchronizeDriver(GCAPS2_SYNCTIMER);
    NtGdiFlush();
    Check(0, 0, __LINE__);
    ReleaseDriverSynchronization();
    Check(0, 1, __LINE__);
    SynchronizeDriver(GCAPS2_SYNCTIMER);
    Check(1, 0, __LINE__);

    ReleaseDriverSynchronization();
    Check(0, 0, __LINE__);

    MoveWhileLocking = TRUE;
    SynchronizeDriver(GCAPS2_SYNCTIMER);
    Check(0, 0, __LINE__);
    ReleaseDriverSynchronization();
    Check(0, 1, __LINE__);

    HoldDriverSynchronization();
    HostSetInterruptTime(1099 * MS);
    SynchronizeDriver(GCAPS2_SYNCTIMER);
    Check(0, 0, __LINE__);
    HostSetInterruptTime(1100 * MS);
    SynchronizeDriver(GCAPS2_SYNCTIMER);
    NtGdiFlush();
    Check(1, 1, __LINE__);
    HoldDriverSynchronization();
    SynchronizeDriver(GCAPS2_SYNCTIMER);
    Check(0, 0, __LINE__);
    ReleaseDriverSynchronization();
    Check(0, 1, __LINE__);

    HostSetInterruptTime(((ULONGLONG)MAXULONG - 9) * MS);
    HoldDriverSynchronization();
    HostSetInterruptTime(((ULONGLONG)MAXULONG + 50) * MS);
    SynchronizeDriver(GCAPS2_SYNCTIMER);
    Check(0, 0, __LINE__);
    HostSetInterruptTime(((ULONGLONG)MAXULONG + 100) * MS);
    SynchronizeDriver(GCAPS2_SYNCTIMER);
    Check(1, 0, __LINE__);
    ReleaseDriverSynchronization();
    Check(0, 1, __LINE__);

    HostSetInterruptTime(5000 * MS);
    HoldDriverUntilPainted();
    AwaitDriverPaint();
    AwaitDriverPaint();
    HOST_CHECK(!IsDriverPainted(FALSE));
    SynchronizeDriver(GCAPS2_SYNCTIMER);
    NtGdiFlush();
    Check(0, 0, __LINE__);
    HOST_CHECK(!IsDriverPainted(TRUE));
    HOST_CHECK(IsDriverPainted(TRUE));
    ReleaseDriverSynchronization();
    Check(0, 1, __LINE__);
    HOST_CHECK(!IsDriverPainted(TRUE));

    HoldDriverUntilPainted();
    HOST_CHECK(IsDriverPainted(FALSE));
    ReleaseDriverSynchronization();
    Check(0, 1, __LINE__);

    HoldDriverUntilPainted();
    AwaitDriverPaint();
    HostSetInterruptTime(5060 * MS);
    HoldDriverUntilPainted();
    SynchronizeDriver(GCAPS2_SYNCTIMER);
    Check(0, 0, __LINE__);
    HostSetInterruptTime(5100 * MS);
    SynchronizeDriver(GCAPS2_SYNCTIMER);
    Check(1, 0, __LINE__);

    HoldDriverUntilPainted();
    SynchronizeDriver(GCAPS2_SYNCTIMER);
    Check(0, 0, __LINE__);
    HOST_CHECK(IsDriverPainted(FALSE));
    ReleaseDriverSynchronization();
    Check(0, 1, __LINE__);

    HoldDriverSynchronization();
    HoldDriverUntilPainted();
    AwaitDriverPaint();
    HOST_CHECK(!IsDriverPainted(TRUE) && !IsDriverPainted(FALSE));
    SynchronizeDriver(GCAPS2_SYNCTIMER);
    Check(0, 0, __LINE__);
    ReleaseDriverSynchronization();
    Check(0, 1, __LINE__);

    HasDetached = TRUE;
    HoldDriverSynchronization();
    NtGdiFlush();
    Check(0, 0, __LINE__);
    ReleaseDriverSynchronization();
    Check(0, 2, __LINE__);
    return HOST_CHECK_DONE();
}
