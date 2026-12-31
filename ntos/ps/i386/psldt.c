/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     i386 process LDT services
 * COPYRIGHT:   Copyright Stefan Ginsberg <stefan.ginsberg@reactos.org>
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

VOID
NTAPI
PspDeleteLdt(
    PEPROCESS Process)
{
    PVOID Table;
    ULONG Size;

    PAGED_CODE();

    /* FIXME - LdtInformation must be null as long as we don't implement VDMs */
    ASSERT(Process->LdtInformation == NULL);
    ASSERT(IsListEmpty(&Process->Pcb.ThreadListHead));

    Table = KiGetProcessLdt(&Process->Pcb, &Size);
    if (!Table) return;

    RtlZeroMemory(&Process->Pcb.LdtDescriptor, sizeof(Process->Pcb.LdtDescriptor));
    ExFreePoolWithTag(Table, TAG_LDT);
    PsReturnProcessNonPagedPoolQuota(Process, Size);
}

VOID
NTAPI
PspDeleteVdmObjects(
    PEPROCESS Process)
{
    if (Process->VdmObjects == NULL)
        return;

    /* FIXME: Need to do more than just freeing the main VdmObjects member! */
    UNIMPLEMENTED;

    ExFreePoolWithTag(Process->VdmObjects, TAG_KERNEL);
    Process->VdmObjects = NULL;
}

NTSTATUS
NTAPI
PspQueryDescriptorThread(
    _In_ PETHREAD Thread,
    _In_ PVOID ThreadInformation,
    _In_ ULONG ThreadInformationLength,
    _Out_opt_ PULONG ReturnLength)
{
    DESCRIPTOR_TABLE_ENTRY DescriptorEntry;
    LDT_ENTRY Descriptor;
    NTSTATUS Status;
    PAGED_CODE();

    if (ThreadInformationLength != sizeof(DESCRIPTOR_TABLE_ENTRY))
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    _SEH2_TRY
    {
        RtlCopyMemory(&DescriptorEntry,
                      ThreadInformation,
                      sizeof(DESCRIPTOR_TABLE_ENTRY));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (!(DescriptorEntry.Selector & 0x4))
    {
        Status = Ke386GetGdtEntryThread(&Thread->Tcb,
                                        DescriptorEntry.Selector & 0xFFFFFFF8,
                                        (PKGDTENTRY)&Descriptor);
        if (!NT_SUCCESS(Status)) return Status;
    }
    else
    {
        ULONG Offset = DescriptorEntry.Selector & 0xFFFFFFF8;
        PVOID Table;
        ULONG Size;

        Status = STATUS_SUCCESS;

        KeEnterCriticalRegion();
        ExAcquirePushLockShared(&KiLdtLock);

        Table = KiGetProcessLdt(&THREAD_TO_PROCESS(Thread)->Pcb, &Size);
        if (!Table)
            Status = STATUS_NO_LDT;
        else if (Offset >= Size)
            Status = STATUS_ACCESS_VIOLATION;
        else
            Descriptor = *(PLDT_ENTRY)((ULONG_PTR)Table + Offset);

        ExReleasePushLockShared(&KiLdtLock);
        KeLeaveCriticalRegion();

        if (!NT_SUCCESS(Status)) return Status;
    }

    _SEH2_TRY
    {
        /* Copy the entry to caller */
        RtlCopyMemory(&((PDESCRIPTOR_TABLE_ENTRY)ThreadInformation)->
                      Descriptor,
                      &Descriptor,
                      sizeof(LDT_ENTRY));
        if (ReturnLength) *ReturnLength = sizeof(LDT_ENTRY);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    return STATUS_SUCCESS;
}
