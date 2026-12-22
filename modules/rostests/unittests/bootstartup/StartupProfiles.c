/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Each debugging startup setting boots with exactly its own debugger and port
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <ndk/ntndk.h>
#include <ntstrsafe.h>
#include <libernt/kdboot.h>
#include <blstartup.h>

#define ENTRY_OPTIONS "KDWATCHDOG=0 NODEBUG DEBUG DEBUGGER=WINDBG DEBUGPORT=COM2 LOCAL_BROADCAST=1 BAUDRATE=115200"

static
VOID
CheckProfile(
    _In_ ULONG Profile,
    _In_ PCSTR EntryOptions,
    _In_ PCSTR Expected,
    _In_ KD_BOOT_DEBUGGER Debugger)
{
    CHAR Options[512];

    RtlStringCbCopyA(Options, sizeof(Options), EntryOptions);
    BlApplyStartupProfile(Options, sizeof(Options), Profile);

    ok(strcmp(Options, Expected) == 0, "profile %lu: got '%s', expected '%s'\n", Profile, Options, Expected);
    ok(KdBootDebugger(Options) == Debugger, "profile %lu: debugger %u, expected %u\n",
       Profile, KdBootDebugger(Options), Debugger);
}

START_TEST(StartupProfiles)
{
    CheckProfile(0, "KDWATCHDOG=0", "KDWATCHDOG=0", KdBootDefault);
    CheckProfile(99, "KDWATCHDOG=0", "KDWATCHDOG=0", KdBootDefault);

    CheckProfile(1, "KDWATCHDOG=0",
                 "KDWATCHDOG=0 DEBUG DEBUGPORT=NET DEBUGPORT=COM1 DEBUGPORT=FILE DEBUGPORT=SCREEN LOCAL_BROADCAST=1 CRASH_RELAY=1",
                 KdBootDefault);

    CheckProfile(4, "KDWATCHDOG=0 SAFEBOOT:NETWORK", "KDWATCHDOG=0 SAFEBOOT:MINIMAL", KdBootDefault);
    CheckProfile(5, "KDWATCHDOG=0 SAFEBOOT:MINIMAL", "KDWATCHDOG=0 SAFEBOOT:NETWORK", KdBootDefault);

    /* Serial port */
    CheckProfile(6, ENTRY_OPTIONS,
                 "KDWATCHDOG=0 BAUDRATE=115200 DEBUG DEBUGGER=LIBERNT DEBUGPORT=COM1",
                 KdBootLibernt);
    CheckProfile(6, "", "DEBUG DEBUGGER=LIBERNT DEBUGPORT=COM1", KdBootLibernt);

    /* Network cable */
    CheckProfile(7, ENTRY_OPTIONS,
                 "KDWATCHDOG=0 BAUDRATE=115200 DEBUG DEBUGGER=LIBERNT DEBUGPORT=NET LOCAL_BROADCAST=1",
                 KdBootLibernt);

    /* Screen */
    CheckProfile(8, ENTRY_OPTIONS,
                 "KDWATCHDOG=0 BAUDRATE=115200 DEBUG DEBUGGER=LIBERNT DEBUGPORT=SCREEN",
                 KdBootLibernt);

    /* Log file */
    CheckProfile(9, ENTRY_OPTIONS,
                 "KDWATCHDOG=0 BAUDRATE=115200 DEBUG DEBUGGER=LIBERNT DEBUGPORT=FILE",
                 KdBootLibernt);

    /* WinDbg on the serial port */
    CheckProfile(10, ENTRY_OPTIONS,
                 "KDWATCHDOG=0 BAUDRATE=115200 DEBUG DEBUGGER=WINDBG DEBUGPORT=COM1",
                 KdBootWinDbgSerial);
    CheckProfile(10, "KDWATCHDOG=0 DEBUGGER=LIBERNT DEBUGPORT=NET DEBUGPORT=SCREEN",
                 "KDWATCHDOG=0 DEBUG DEBUGGER=WINDBG DEBUGPORT=COM1",
                 KdBootWinDbgSerial);
}
