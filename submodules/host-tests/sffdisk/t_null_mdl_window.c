/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A chunked SD transfer over a null-VA master MDL must not perform null-base pointer arithmetic
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Upper storage drivers hand down MDLs whose virtual address is NULL when the
 * MDL was built over locked pages without a buffer VA. A transfer larger than
 * SFFDISK_MAX_TRANSFER_SIZE is split into windows, and each window offset is
 * added to that base. Adding a nonzero offset to a null pointer is undefined
 * behavior (ISO C 6.5.6) and the kernel UBSan instrumentation reports it as a
 * pointer-overflow at readwrite.c. The arithmetic has to be done on the
 * address value, and the resulting partial MDL must cover the same pages.
 * Built with -fsanitize=undefined: the run aborts on the unfixed arithmetic.
 */

#include "drivers/storage/class/sffdisk/readwrite.c"
#include <hostrt.h>

static PVOID PartialVa[2];
static ULONG PartialLength[2];
static ULONG BuildCalls;
static ULONG SubmitCalls;

NTSTATUS SffdiskAcquireBusRequest(PSFFDISK_DEVICE_EXTENSION DeviceExtension, PIRP Irp, BOOLEAN Lock)
{
    (void)DeviceExtension;
    (void)Irp;
    (void)Lock;
    return STATUS_SUCCESS;
}

VOID SffdiskReleaseBusRequest(PSFFDISK_DEVICE_EXTENSION DeviceExtension)
{
    (void)DeviceExtension;
}

NTSTATUS SdBusSubmitRequestAsync(PVOID InterfaceContext, PSDBUS_REQUEST_PACKET Packet, PIRP Irp,
                                 PIO_COMPLETION_ROUTINE CompletionRoutine, PVOID UserContext)
{
    (void)InterfaceContext;
    (void)Packet;
    SubmitCalls++;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    CompletionRoutine(NULL, Irp, UserContext);
    return STATUS_PENDING;
}

VOID NTAPI IoBuildPartialMdl(PMDL SourceMdl, PMDL TargetMdl, PVOID VirtualAddress, ULONG Length)
{
    (void)SourceMdl;
    (void)TargetMdl;
    if (BuildCalls < 2)
    {
        PartialVa[BuildCalls] = VirtualAddress;
        PartialLength[BuildCalls] = Length;
    }
    BuildCalls++;
}

int main(void)
{
    static SFFDISK_DEVICE_EXTENSION Extension;
    static DEVICE_OBJECT Device, Lower;
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Extension.HighCapacity = Extension.Present = Extension.MediaPresent = TRUE;
    Extension.BytesPerSector = 512;
    Extension.TotalSectors = 1 << 20;
    Extension.LowerDevice = &Lower;
    IoInitializeRemoveLock(&Extension.RemoveLock, TAG_SFFDISK, 0, 0);
    Lower.StackSize = 1;
    Device.DeviceExtension = &Extension;

    /* A master MDL over locked pages: no virtual address, as upper drivers build them */
    IoAllocateMdl(NULL, SFFDISK_MAX_TRANSFER_SIZE + 0x1000, FALSE, FALSE, Irp);
    HOST_CHECK(MmGetMdlVirtualAddress(Irp->MdlAddress) == NULL);
    Stack->MajorFunction = IRP_MJ_READ;
    Stack->Parameters.Read.Length = SFFDISK_MAX_TRANSFER_SIZE + 0x1000;
    SffdiskReadWrite(&Device, Irp);

    HOST_CHECK(Irp->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(Irp->IoStatus.Information == SFFDISK_MAX_TRANSFER_SIZE + 0x1000);
    HOST_CHECK(SubmitCalls == 2);
    HOST_CHECK(BuildCalls == 2);
    /* Each window starts at its offset within the original VA range */
    HOST_CHECK(PartialVa[0] == NULL && PartialLength[0] == SFFDISK_MAX_TRANSFER_SIZE);
    HOST_CHECK(PartialVa[1] == (PVOID)(ULONG_PTR)SFFDISK_MAX_TRANSFER_SIZE && PartialLength[1] == 0x1000);

    IoFreeMdl(Irp->MdlAddress);
    return HOST_CHECK_DONE();
}
