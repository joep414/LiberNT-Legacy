/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A driver load or unload in the system process never reads the name in the caller's memory, which may belong to its session
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/iomgr/drvobj.c"
#include <hostrt.h>

#define SERVICE_NAME L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Test"

static WCHAR SessionMemory[] = SERVICE_NAME;
static BOOLEAN InWorker;
ERESOURCE IopDriverLoadResource;
static ULONG Opens, WorkerReads;

const LUID SeLoadDriverPrivilege = { SE_LOAD_DRIVER_PRIVILEGE, 0 };

KPROCESSOR_MODE NTAPI KeGetPreviousMode(VOID) { return KernelMode; }
BOOLEAN NTAPI SeSinglePrivilegeCheck(LUID Privilege, KPROCESSOR_MODE Mode) { return TRUE; }
BOOLEAN NTAPI PsIsSystemThread(PETHREAD Thread) { return InWorker; }

NTSTATUS NTAPI ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    PUNICODE_STRING Name = ObjectAttributes->ObjectName;

    Opens++;
    HOST_CHECK(InWorker);
    if (Name->Buffer >= SessionMemory && Name->Buffer < SessionMemory + RTL_NUMBER_OF(SessionMemory))
        WorkerReads++;
    else
        HOST_CHECK(Name->Length == sizeof(SERVICE_NAME) - sizeof(WCHAR) && !memcmp(Name->Buffer, SERVICE_NAME, Name->Length));
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    InWorker = TRUE;
    HostRunWorkItems();
    InWorker = FALSE;
    HOST_CHECK(((PKEVENT)Object)->Header.SignalState != 0);
    return STATUS_SUCCESS;
}

int main(void)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(SessionMemory);

    HOST_CHECK(NtLoadDriver(&Name) == STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK_MSG(Opens == 1 && WorkerReads == 0, "load: %u opens, %u with the caller's name", Opens, WorkerReads);

    Opens = WorkerReads = 0;
    HOST_CHECK(NtUnloadDriver(&Name) == STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK_MSG(Opens == 1 && WorkerReads == 0, "unload: %u opens, %u with the caller's name", Opens, WorkerReads);

    Opens = 0;
    HostPoolFailAfter = 0;
    HOST_CHECK(NtLoadDriver(&Name) == STATUS_NO_MEMORY);
    HOST_CHECK(Opens == 0);
    return HOST_CHECK_DONE();
}
