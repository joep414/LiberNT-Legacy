/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reads and writes of an SD disk wait in the bus driver, not in the thread that sent them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/class/sffdisk/sffdisk.c"
#include "drivers/storage/class/sffdisk/readwrite.c"
#include <hostrt.h>

#define CHUNK SFFDISK_MAX_TRANSFER_SIZE

/* What the bus driver holds */
static struct { PSDBUS_REQUEST_PACKET Packet; PIRP Irp; PIO_COMPLETION_ROUTINE Done; PVOID Context; } Queue[8];
static ULONG Queued, RefuseAt, FailAt;

static SFFDISK_DEVICE_EXTENSION Extension;
static DEVICE_OBJECT Disk, Lower;

NTSTATUS SdBusSubmitRequest(PVOID InterfaceContext, PSDBUS_REQUEST_PACKET Packet)
{
    (void)InterfaceContext;
    (void)Packet;
    HostFail("a transfer blocked the thread that sent it");
}

VOID NTAPI IoBuildPartialMdl(PMDL SourceMdl, PMDL TargetMdl, PVOID VirtualAddress, ULONG Length)
{
    HOST_CHECK(VirtualAddress >= MmGetMdlVirtualAddress(SourceMdl));
    HOST_CHECK((PUCHAR)VirtualAddress + Length <= (PUCHAR)MmGetMdlVirtualAddress(SourceMdl) + MmGetMdlByteCount(SourceMdl));
    HOST_CHECK(MmGetMdlVirtualAddress(TargetMdl) == VirtualAddress && MmGetMdlByteCount(TargetMdl) == Length);
}

static VOID Finish(ULONG Index, NTSTATUS Status)
{
    PIRP Irp = Queue[Index].Irp;

    HOST_CHECK(Irp != NULL);
    Queue[Index].Irp = NULL;
    Irp->IoStatus.Status = Status;
    HOST_CHECK(Queue[Index].Done(NULL, Irp, Queue[Index].Context) == STATUS_MORE_PROCESSING_REQUIRED);
}

NTSTATUS SdBusSubmitRequestAsync(PVOID InterfaceContext, PSDBUS_REQUEST_PACKET Packet, PIRP Irp,
                                 PIO_COMPLETION_ROUTINE CompletionRoutine, PVOID UserContext)
{
    ULONG Index = Queued;

    (void)InterfaceContext;
    HOST_CHECK(Irp->CurrentLocation > 1);
    /* Refused before the bus driver saw it: nobody calls the completion routine */
    if (RefuseAt == Index + 1)
        return STATUS_INSUFFICIENT_RESOURCES;
    Queue[Index].Packet = Packet;
    Queue[Index].Irp = Irp;
    Queue[Index].Done = CompletionRoutine;
    Queue[Index].Context = UserContext;
    Queued++;
    /* Failed by the bus driver at once: the completion routine has run */
    if (FailAt == Index + 1)
    {
        Finish(Index, STATUS_SD_CARD_REMOVED);
        return STATUS_SD_CARD_REMOVED;
    }
    return STATUS_PENDING;
}

static PIRP Send(UCHAR Major, ULONG Sector, ULONG Length, NTSTATUS Expected)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    IoAllocateMdl((PVOID)(ULONG_PTR)0x10000, Length, FALSE, FALSE, Irp);
    Stack->DeviceObject = &Disk;
    Stack->MajorFunction = Major;
    Stack->Parameters.Read.Length = Length;
    Stack->Parameters.Read.ByteOffset.QuadPart = (LONGLONG)Sector * 512;
    Status = SffdiskReadWrite(&Disk, Irp);
    HOST_CHECK_MSG(Status == Expected, "the dispatch routine returned 0x%08x", (unsigned)Status);
    /* One that is not pending is complete already */
    HOST_CHECK(!!(Stack->Control & SL_PENDING_RETURNED) == (Status == STATUS_PENDING));
    return Irp;
}

static VOID Check(PIRP Irp, ULONG Completed, NTSTATUS Status, ULONG Information)
{
    HOST_CHECK_MSG(HostCompletedIrps == Completed, "%u requests were completed, not %u", (unsigned)HostCompletedIrps, (unsigned)Completed);
    HOST_CHECK_MSG(Irp->IoStatus.Status == Status && Irp->IoStatus.Information == Information, "the request ended with 0x%08x after %u bytes",
                   (unsigned)Irp->IoStatus.Status, (unsigned)Irp->IoStatus.Information);
    IoFreeMdl(Irp->MdlAddress);
    free(Irp);
}

static VOID Begin(VOID)
{
    HOST_CHECK(!Extension.OutstandingBusRequests && Extension.RemoveLock.Common.IoCount == 1);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%d blocks of pool were not freed", (int)(HostPoolAllocations - HostPoolFrees));
    Queued = RefuseAt = FailAt = HostCompletedIrps = 0;
}

int main(void)
{
    PIRP First, Second;
    ULONG i;

    Disk.DeviceExtension = &Extension;
    Lower.StackSize = 1;
    Extension.Self = &Disk;
    Extension.LowerDevice = &Lower;
    Extension.InterfaceOpen = Extension.Present = Extension.MediaPresent = Extension.HighCapacity = TRUE;
    Extension.DevicePowerState = PowerDeviceD0;
    Extension.BytesPerSector = 512;
    Extension.TotalSectors = 1 << 20;
    InitializeListHead(&Extension.ChannelAvailable);
    KeInitializeSpinLock(&Extension.BusRequestLock);
    KeInitializeEvent(&Extension.BusRequestsDrained, NotificationEvent, TRUE);
    IoInitializeRemoveLock(&Extension.RemoveLock, TAG_SFFDISK, 0, 0);

    /* The second request reaches the bus driver while the first one is under way */
    Begin();
    First = Send(IRP_MJ_READ, 8, 512, STATUS_PENDING);
    Second = Send(IRP_MJ_WRITE, 100, 4096, STATUS_PENDING);
    HOST_CHECK(Queued == 2 && !HostCompletedIrps && Extension.OutstandingBusRequests == 2);
    HOST_CHECK(Queue[0].Packet->Parameters.DeviceCommand.CmdDesc.Cmd == SDCMD_READ_SINGLE_BLOCK);
    HOST_CHECK(Queue[0].Packet->Parameters.DeviceCommand.Mdl == First->MdlAddress);
    HOST_CHECK(Queue[1].Packet->Parameters.DeviceCommand.CmdDesc.Cmd == SDCMD_WRITE_MULTIPLE_BLOCK);
    HOST_CHECK(Queue[1].Packet->Parameters.DeviceCommand.Argument == 100);
    Finish(0, STATUS_SUCCESS);
    Check(First, 1, STATUS_SUCCESS, 512);
    Finish(1, STATUS_SUCCESS);
    Check(Second, 2, STATUS_SUCCESS, 4096);

    /* A long request is queued as a whole and ends with its last part, whichever that is */
    Begin();
    First = Send(IRP_MJ_READ, 1000, 2 * CHUNK + 4096, STATUS_PENDING);
    HOST_CHECK(Queued == 3 && Extension.OutstandingBusRequests == 1);
    for (i = 0; i < 3; i++)
    {
        ULONG Length = i == 2 ? 4096 : CHUNK;

        HOST_CHECK(Queue[i].Packet->Parameters.DeviceCommand.Argument == 1000 + i * (CHUNK / 512));
        HOST_CHECK(Queue[i].Packet->Parameters.DeviceCommand.Length == Length);
        HOST_CHECK(MmGetMdlByteCount(Queue[i].Packet->Parameters.DeviceCommand.Mdl) == Length);
        HOST_CHECK(MmGetMdlVirtualAddress(Queue[i].Packet->Parameters.DeviceCommand.Mdl) == (PVOID)(ULONG_PTR)(0x10000 + i * CHUNK));
    }
    Finish(2, STATUS_SUCCESS);
    Finish(0, STATUS_SUCCESS);
    HOST_CHECK(!HostCompletedIrps);
    Finish(1, STATUS_SUCCESS);
    Check(First, 1, STATUS_SUCCESS, 2 * CHUNK + 4096);

    /* The first part that failed says how much was transferred, and why no more */
    Begin();
    First = Send(IRP_MJ_WRITE, 0, 3 * CHUNK, STATUS_PENDING);
    Finish(2, STATUS_SD_DATA_CRC_ERROR);
    Finish(1, STATUS_SD_DATA_TIMEOUT);
    Finish(0, STATUS_SUCCESS);
    Check(First, 1, STATUS_DEVICE_DATA_ERROR, CHUNK);

    /* A part the bus driver never got */
    Begin();
    RefuseAt = 2;
    First = Send(IRP_MJ_READ, 0, 3 * CHUNK, STATUS_PENDING);
    HOST_CHECK(Queued == 1 && !HostCompletedIrps);
    Finish(0, STATUS_SUCCESS);
    Check(First, 1, STATUS_INSUFFICIENT_RESOURCES, CHUNK);
    Begin();
    RefuseAt = 1;
    Check(Send(IRP_MJ_READ, 0, 512, STATUS_PENDING), 1, STATUS_INSUFFICIENT_RESOURCES, 0);

    /* A part that failed before the bus driver returned */
    Begin();
    FailAt = 1;
    Check(Send(IRP_MJ_READ, 0, 512, STATUS_PENDING), 1, STATUS_NO_MEDIA_IN_DEVICE, 0);

    /* No memory, at each allocation in turn: after the MDL of the request, which the test makes */
    for (i = 1; i < 8; i++)
    {
        ULONG k;

        Begin();
        HostPoolFailAfter = i;
        First = HostAllocateIrp(2);
        IoAllocateMdl((PVOID)(ULONG_PTR)0x10000, 2 * CHUNK, FALSE, FALSE, First);
        IoGetCurrentIrpStackLocation(First)->MajorFunction = IRP_MJ_READ;
        IoGetCurrentIrpStackLocation(First)->Parameters.Read.Length = 2 * CHUNK;
        SffdiskReadWrite(&Disk, First);
        for (k = 0; k < Queued; k++)
            Finish(k, STATUS_SUCCESS);
        if (HostPoolFailAfter >= 0)
        {
            HostPoolFailAfter = -1;
            Check(First, 1, STATUS_SUCCESS, 2 * CHUNK);
            break;
        }
        Check(First, 1, STATUS_INSUFFICIENT_RESOURCES, Queued * CHUNK);
    }
    HOST_CHECK(i == 6); /* The transfer, and a partial MDL and an IRP for each part */
    Begin();
    return HOST_CHECK_DONE();
}
