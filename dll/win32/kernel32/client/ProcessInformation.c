/*
 * PROJECT:     ReactOS Win32 Base API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Get/SetProcessInformation
 * COPYRIGHT:   Copyright 1996, 1998 Alexandre Julliard
 */

#include "k32_api.h"
#include <ndk/exfuncs.h>

#define NDEBUG
#include <debug.h>

BOOL
WINAPI
GetProcessInformation(
    _In_ HANDLE hProcess,
    _In_ PROCESS_INFORMATION_CLASS ProcessInformationClass,
    _Out_writes_bytes_(ProcessInformationSize) PVOID ProcessInformation,
    _In_ DWORD ProcessInformationSize)
{
    NTSTATUS Status;

    switch (ProcessInformationClass)
    {
        case ProcessPowerThrottling:
            Status = NtQueryInformationProcess(hProcess, ProcessPowerThrottlingState, ProcessInformation, ProcessInformationSize, NULL);
            break;

        case ProcessMemoryPriority:
            Status = NtQueryInformationProcess(hProcess, ProcessPagePriority, ProcessInformation, ProcessInformationSize, NULL);
            break;

        case ProcessMachineTypeInfo:
        {
            PROCESS_MACHINE_INFORMATION *MachineInformation = ProcessInformation;
            SYSTEM_SUPPORTED_PROCESSOR_ARCHITECTURES_INFORMATION Machines[8];
            ULONG Index;

            if (ProcessInformationSize != sizeof(*MachineInformation))
            {
                SetLastError(ERROR_BAD_LENGTH);
                return FALSE;
            }

            RtlZeroMemory(Machines, sizeof(Machines));
            Status = NtQuerySystemInformationEx(SystemSupportedProcessorArchitectures2, &hProcess, sizeof(hProcess),
                                                Machines, sizeof(Machines) - sizeof(Machines[0]), NULL);
            if (!NT_SUCCESS(Status))
                break;

            Index = 0;
            while (Machines[Index].Machine && !Machines[Index].Process)
                Index++;
            if (!Machines[Index].Machine)
            {
                Status = STATUS_NOT_SUPPORTED;
                break;
            }

            MachineInformation->ProcessMachine = Machines[Index].Machine;
            MachineInformation->Res0 = 0;
            MachineInformation->MachineAttributes = 0;
            if (Machines[Index].UserMode)
                MachineInformation->MachineAttributes |= UserEnabled;
            if (Machines[Index].KernelMode)
                MachineInformation->MachineAttributes |= KernelEnabled;
            if (Machines[Index].WoW64Container)
                MachineInformation->MachineAttributes |= Wow64Container;
            break;
        }

        default:
            DPRINT1("GetProcessInformation: unsupported class %d\n", ProcessInformationClass);
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
    }

    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    return TRUE;
}

BOOL
WINAPI
SetProcessInformation(
    _In_ HANDLE hProcess,
    _In_ PROCESS_INFORMATION_CLASS ProcessInformationClass,
    _In_reads_bytes_(ProcessInformationSize) PVOID ProcessInformation,
    _In_ DWORD ProcessInformationSize)
{
    NTSTATUS Status;

    switch (ProcessInformationClass)
    {
        case ProcessPowerThrottling:
            Status = NtSetInformationProcess(hProcess, ProcessPowerThrottlingState, ProcessInformation, ProcessInformationSize);
            break;

        case ProcessMemoryPriority:
            Status = NtSetInformationProcess(hProcess, ProcessPagePriority, ProcessInformation, ProcessInformationSize);
            break;

        default:
            DPRINT1("SetProcessInformation: unsupported class %d\n", ProcessInformationClass);
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
    }

    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    return TRUE;
}
