/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GetProcessInformation reports the machine of the program a process runs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static USHORT
ImageMachine(VOID)
{
    PBYTE Base = (PBYTE)GetModuleHandleW(NULL);
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);

    return Headers->FileHeader.Machine;
}

static VOID
CheckMachine(HANDLE Process, PCSTR Name)
{
    PROCESS_MACHINE_INFORMATION Info;
    BOOL Result;

    RtlFillMemory(&Info, sizeof(Info), 0xCC);
    SetLastError(0xdeadbeef);
    Result = GetProcessInformation(Process, ProcessMachineTypeInfo, &Info, sizeof(Info));
    ok(Result, "%s: GetProcessInformation failed: %lu\n", Name, GetLastError());
    if (!Result)
        return;
    ok(Info.ProcessMachine == ImageMachine(), "%s: machine %#x, the image is %#x\n", Name, Info.ProcessMachine,
       ImageMachine());
    ok(Info.Res0 == 0, "%s: Res0 is %#x\n", Name, Info.Res0);
    ok(Info.MachineAttributes & UserEnabled, "%s: attributes %#x\n", Name, Info.MachineAttributes);
}

START_TEST(ProcessMachineType)
{
    HANDLE Process;

    CheckMachine(GetCurrentProcess(), "pseudo handle");

    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, GetCurrentProcessId());
    ok(Process != NULL, "OpenProcess failed: %lu\n", GetLastError());
    if (Process)
    {
        CheckMachine(Process, "limited handle");
        CloseHandle(Process);
    }
}
