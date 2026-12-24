/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Showing the device installation progress lists the devices at most once a second
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The host C library has its own timeval */
#define timeval setup_timeval
#include "live_setup_head.h"
#undef timeval
#define NDEBUG
#include <debug.h>

#define DEVICES 40

static ULONGLONG Now, InstallEnds;
static ULONG Queries, Shown, LastCompleted, LastTotal;
static DWORD FailWait;

static ULONG Installed(VOID)
{
    return Now >= InstallEnds ? DEVICES : (ULONG)(Now * DEVICES / InstallEnds);
}

static VOID DisplayDeviceBootStatus(ULONG Completed, ULONG Total)
{
    Shown++;
    LastCompleted = Completed;
    LastTotal = Total;
}

static BOOL QueryDeviceInstallProgress(PULONG InstalledDevices, PULONG TotalDevices)
{
    Queries++;
    *InstalledDevices = Installed();
    *TotalDevices = DEVICES;
    return TRUE;
}

DWORD WINAPI CMP_WaitNoPendingInstallEvents(DWORD Timeout)
{
    if (FailWait)
        return FailWait;
    if (Timeout == INFINITE || Now + Timeout >= InstallEnds)
    {
        Now = InstallEnds;
        return WAIT_OBJECT_0;
    }
    Now += Timeout;
    return WAIT_TIMEOUT;
}

#include "device_progress_code.h"

static unsigned Checks, Failures;

#define CHECK(e, What) do { Checks++; if (!(e)) { Failures++; printf("check failed: %s\n", What); } } while (0)

static DWORD Run(BOOL ShowStatus, ULONGLONG Milliseconds, PULONG InstalledDevices, PULONG TotalDevices)
{
    Now = 0;
    InstallEnds = Milliseconds;
    Queries = Shown = LastCompleted = LastTotal = 0;
    return WaitForDeviceInstall(ShowStatus, InstalledDevices, TotalDevices);
}

int main(void)
{
    ULONG InstalledDevices, TotalDevices;

    CHECK(Run(TRUE, 20000, &InstalledDevices, &TotalDevices) == WAIT_OBJECT_0, "the wait failed");
    printf("%u device listings in a 20 s installation\n", Queries);
    CHECK(Queries <= 22, "the devices were listed more than once a second");
    CHECK(Shown >= 10, "the progress was not kept up to date");
    CHECK(LastCompleted == DEVICES && LastTotal == DEVICES, "the last progress shown is not the final one");
    CHECK(InstalledDevices == DEVICES && TotalDevices == DEVICES, "the final counts were not returned");
    CHECK(Now == InstallEnds, "the wait went on after the installation ended");

    CHECK(Run(TRUE, 30, &InstalledDevices, &TotalDevices) == WAIT_OBJECT_0, "a short wait failed");
    CHECK(LastCompleted == DEVICES && LastTotal == DEVICES, "a short installation did not show the final progress");
    CHECK(Now == 30, "a short wait went on after the installation ended");

    CHECK(Run(FALSE, 20000, &InstalledDevices, &TotalDevices) == WAIT_OBJECT_0, "the silent wait failed");
    CHECK(Shown == 0, "the silent wait showed the progress");
    CHECK(InstalledDevices == DEVICES && TotalDevices == DEVICES, "the silent wait did not return the final counts");

    FailWait = WAIT_FAILED;
    CHECK(Run(TRUE, 20000, &InstalledDevices, &TotalDevices) == WAIT_FAILED, "a failed wait was not reported");

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
