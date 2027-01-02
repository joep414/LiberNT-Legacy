/*
 * PROJECT:     LiberNT SD/MMC Storage Class Driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     IRP_MJ_READ and IRP_MJ_WRITE dispatch
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

/* INCLUDES *******************************************************************/

#include "sffdisk.h"

#define NDEBUG
#include <debug.h>

/* PRIVATE DEFINITIONS ********************************************************/

struct _SFFDISK_TRANSFER;

/* One SD command of a read or write, at most SFFDISK_MAX_TRANSFER_SIZE long */
typedef struct _SFFDISK_CHUNK
{
    struct _SFFDISK_TRANSFER *Transfer;
    SDBUS_REQUEST_PACKET Packet;
    PIRP Irp;
    PMDL PartialMdl;
    ULONG Offset;
    NTSTATUS Status;
    BOOLEAN Completed;
} SFFDISK_CHUNK, *PSFFDISK_CHUNK;

/* A read or write under way in the bus driver */
typedef struct _SFFDISK_TRANSFER
{
    PSFFDISK_DEVICE_EXTENSION DeviceExtension;
    PIRP Irp;
    volatile LONG Pending;  /* Chunks under way, and one for SffdiskReadWrite while it submits them */
    ULONG ChunkCount;
    SFFDISK_CHUNK Chunks[ANYSIZE_ARRAY];
} SFFDISK_TRANSFER, *PSFFDISK_TRANSFER;

/* PRIVATE FUNCTIONS **********************************************************/

static
NTSTATUS
SffdiskMapBusStatus(
    _In_ NTSTATUS BusStatus)
{
    if (NT_SUCCESS(BusStatus))
    {
        return BusStatus;
    }

    switch (BusStatus)
    {
        case STATUS_IO_TIMEOUT:
        case STATUS_SD_CMD_TIMEOUT:
        case STATUS_SD_DATA_TIMEOUT:
            return STATUS_DEVICE_DATA_ERROR;

        case STATUS_DEVICE_NOT_CONNECTED:
        case STATUS_SD_CARD_NOT_DETECTED:
        case STATUS_SD_CARD_REMOVED:
            return STATUS_NO_MEDIA_IN_DEVICE;

        case STATUS_SD_CMD_CRC_ERROR:
        case STATUS_SD_DATA_CRC_ERROR:
            return STATUS_CRC_ERROR;

        case STATUS_SD_WRITE_PROTECTED:
            return STATUS_MEDIA_WRITE_PROTECTED;

        default:
            return BusStatus;
    }
}

/**
 * @brief Describe a single read or write transfer to the SD/eMMC card.
 *
 * Selects the appropriate SD command: CMD17/CMD18 for reads, CMD24/CMD25
 * for writes.
 *
 * @param[out] Packet          The request packet to fill in.
 * @param[in] DeviceExtension  Pointer to the sffdisk device extension.
 * @param[in] StartSector      First sector to read or write.
 * @param[in] SectorCount      Number of sectors to transfer.
 * @param[in] Mdl              MDL describing the data buffer.
 * @param[in] TransferLength   Total bytes to transfer.
 * @param[in] IsWrite          TRUE for a write operation, FALSE for a read.
 */
static
VOID
SffdiskBuildTransferPacket(
    _Out_ PSDBUS_REQUEST_PACKET Packet,
    _In_ PSFFDISK_DEVICE_EXTENSION DeviceExtension,
    _In_ ULONGLONG StartSector,
    _In_ ULONG SectorCount,
    _In_ PMDL Mdl,
    _In_ ULONG TransferLength,
    _In_ BOOLEAN IsWrite)
{
    ULONG Argument;

    SD_INIT_REQUEST_PACKET(Packet, SDRF_DEVICE_COMMAND);

    /*
     * Set up the command descriptor based on transfer direction and block count.
     *
     * Read:
     *   CMD17 (READ_SINGLE_BLOCK)   - for 1 sector
     *   CMD18 (READ_MULTIPLE_BLOCK) - for >1 sectors
     *
     * Write:
     *   CMD24 (WRITE_BLOCK)           - for 1 sector
     *   CMD25 (WRITE_MULTIPLE_BLOCK)  - for >1 sectors
     */
    if (IsWrite)
    {
        if (SectorCount == 1)
        {
            Packet->Parameters.DeviceCommand.CmdDesc.Cmd = SDCMD_WRITE_BLOCK;
            Packet->Parameters.DeviceCommand.CmdDesc.TransferType = SDTT_SINGLE_BLOCK;
        }
        else
        {
            Packet->Parameters.DeviceCommand.CmdDesc.Cmd = SDCMD_WRITE_MULTIPLE_BLOCK;
            Packet->Parameters.DeviceCommand.CmdDesc.TransferType = SDTT_MULTI_BLOCK;
        }
        Packet->Parameters.DeviceCommand.CmdDesc.TransferDirection = SDTD_WRITE;
    }
    else
    {
        if (SectorCount == 1)
        {
            Packet->Parameters.DeviceCommand.CmdDesc.Cmd = SDCMD_READ_SINGLE_BLOCK;
            Packet->Parameters.DeviceCommand.CmdDesc.TransferType = SDTT_SINGLE_BLOCK;
        }
        else
        {
            Packet->Parameters.DeviceCommand.CmdDesc.Cmd = SDCMD_READ_MULTIPLE_BLOCK;
            Packet->Parameters.DeviceCommand.CmdDesc.TransferType = SDTT_MULTI_BLOCK;
        }
        Packet->Parameters.DeviceCommand.CmdDesc.TransferDirection = SDTD_READ;
    }

    Packet->Parameters.DeviceCommand.CmdDesc.CmdClass = SDCC_STANDARD;
    Packet->Parameters.DeviceCommand.CmdDesc.ResponseType = SDRT_1;

    /*
     * Address argument:
     *   - SDHC/SDXC/eMMC (HighCapacity): block address (sector number)
     *   - SDSC (standard capacity): byte address (sector number * 512)
     */
    if (DeviceExtension->HighCapacity)
    {
        Argument = (ULONG)StartSector;
    }
    else
    {
        Argument = (ULONG)(StartSector * DeviceExtension->BytesPerSector);
    }

    Packet->Parameters.DeviceCommand.Argument = Argument;
    Packet->Parameters.DeviceCommand.Mdl = Mdl;
    Packet->Parameters.DeviceCommand.Length = TransferLength;
}

/**
 * @brief Drop a reference to a transfer, and end its IRP with the last one.
 *
 * The chunks can end in any order. The first one in the transfer that failed
 * tells how many bytes are valid, and why there are no more.
 */
static
VOID
SffdiskDereferenceTransfer(
    _In_ PSFFDISK_TRANSFER Transfer)
{
    PSFFDISK_DEVICE_EXTENSION DeviceExtension = Transfer->DeviceExtension;
    PIRP Irp = Transfer->Irp;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG BytesDone;
    ULONG Index;

    if (InterlockedDecrement(&Transfer->Pending) != 0)
    {
        return;
    }

    BytesDone = IoGetCurrentIrpStackLocation(Irp)->Parameters.Read.Length;
    for (Index = 0; Index < Transfer->ChunkCount; Index++)
    {
        if (!NT_SUCCESS(Transfer->Chunks[Index].Status))
        {
            Status = Transfer->Chunks[Index].Status;
            BytesDone = Transfer->Chunks[Index].Offset;
            DPRINT1("SffdiskReadWrite: Transfer failed after %lu bytes (0x%08lx)\n",
                    BytesDone, Status);
            break;
        }
    }
    ExFreePoolWithTag(Transfer, TAG_SFFDISK);

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = BytesDone;
    SffdiskReleaseBusRequest(DeviceExtension);
    IoReleaseRemoveLock(&DeviceExtension->RemoveLock, Irp);
    IoCompleteRequest(Irp, (NT_SUCCESS(Status) ? IO_DISK_INCREMENT : IO_NO_INCREMENT));
}

static
VOID
SffdiskFinishChunk(
    _In_ PSFFDISK_CHUNK Chunk,
    _In_ NTSTATUS Status)
{
    Chunk->Status = Status;
    Chunk->Completed = TRUE;

    if (Chunk->PartialMdl != NULL)
    {
        IoFreeMdl(Chunk->PartialMdl);
    }
    if (Chunk->Irp != NULL)
    {
        IoFreeIrp(Chunk->Irp);
    }

    SffdiskDereferenceTransfer(Chunk->Transfer);
}

static
NTSTATUS
NTAPI
SffdiskChunkCompletion(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    /* This frees the IRP, which is the chunk's own */
    SffdiskFinishChunk((PSFFDISK_CHUNK)Context,
                       SffdiskMapBusStatus(Irp->IoStatus.Status));
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/**
 * @brief Hand one chunk of a transfer to the bus driver, without waiting for it.
 *
 * The chunk always ends in SffdiskFinishChunk. The caller holds a reference to
 * the transfer.
 *
 * @return FALSE if the chunk has already failed.
 */
static
BOOLEAN
SffdiskSubmitChunk(
    _In_ PSFFDISK_CHUNK Chunk,
    _In_ ULONGLONG StartSector,
    _In_ ULONG Length,
    _In_ BOOLEAN IsWrite)
{
    PSFFDISK_TRANSFER Transfer = Chunk->Transfer;
    PSFFDISK_DEVICE_EXTENSION DeviceExtension = Transfer->DeviceExtension;
    PMDL Mdl = Transfer->Irp->MdlAddress;
    NTSTATUS Status;

    InterlockedIncrement(&Transfer->Pending);

    if (Transfer->ChunkCount != 1)
    {
        /*
         * An MDL can carry a null virtual address when the upper driver built
         * it over locked pages rather than a user or system buffer. The offset
         * arithmetic is still required to land inside the original VA range
         * for IoBuildPartialMdl, so perform it on the address value itself:
         * pointer arithmetic on a null base is undefined behavior and the
         * kernel UBSan instrumentation reports it.
         */
        PVOID WindowVa = (PVOID)((ULONG_PTR)MmGetMdlVirtualAddress(Mdl) + Chunk->Offset);

        Chunk->PartialMdl = IoAllocateMdl(WindowVa, Length, FALSE, FALSE, NULL);
        if (Chunk->PartialMdl == NULL)
        {
            SffdiskFinishChunk(Chunk, STATUS_INSUFFICIENT_RESOURCES);
            return FALSE;
        }

        IoBuildPartialMdl(Mdl, Chunk->PartialMdl, WindowVa, Length);
        Mdl = Chunk->PartialMdl;
    }

    Chunk->Irp = IoAllocateIrp(DeviceExtension->LowerDevice->StackSize, FALSE);
    if (Chunk->Irp == NULL)
    {
        SffdiskFinishChunk(Chunk, STATUS_INSUFFICIENT_RESOURCES);
        return FALSE;
    }

    SffdiskBuildTransferPacket(&Chunk->Packet,
                               DeviceExtension,
                               StartSector,
                               Length / DeviceExtension->BytesPerSector,
                               Mdl,
                               Length,
                               IsWrite);

    Status = SdBusSubmitRequestAsync(DeviceExtension->BusInterface.Context,
                                     &Chunk->Packet,
                                     Chunk->Irp,
                                     SffdiskChunkCompletion,
                                     Chunk);
    if (NT_SUCCESS(Status))
    {
        return TRUE;
    }

    /* An error can come from the bus driver, which has completed the IRP, or
     * from before the bus driver saw the IRP. */
    if (!Chunk->Completed)
    {
        SffdiskFinishChunk(Chunk, SffdiskMapBusStatus(Status));
    }
    return FALSE;
}

/* DISPATCH FUNCTION **********************************************************/

/**
 * @brief Handle IRP_MJ_READ and IRP_MJ_WRITE for the SD disk device.
 *
 * Validates alignment and size requirements, then queues the SD bus commands
 * of the transfer and returns without waiting for them, so that the bus driver
 * has the next command at hand when one ends. Large transfers are split into
 * chunks of SFFDISK_MAX_TRANSFER_SIZE.
 *
 * @param[in]     DeviceObject  Pointer to the device object (our FDO).
 * @param[in,out] Irp           Pointer to the read/write I/O request packet.
 *
 * @return STATUS_PENDING once the transfer is under way, or the status the
 *         request was completed with.
 */
NTSTATUS
NTAPI
SffdiskReadWrite(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PSFFDISK_DEVICE_EXTENSION DeviceExtension;
    PIO_STACK_LOCATION IrpSp;
    NTSTATUS Status;
    ULONGLONG ByteOffset;
    ULONG TransferLength;
    ULONGLONG StartSector;
    ULONG SectorCount;
    BOOLEAN IsWrite;
    PMDL Mdl;
    PSFFDISK_TRANSFER Transfer;
    SIZE_T TransferSize;
    ULONG ChunkCount;
    ULONG Index;
    ULONGLONG LastSector;

    DeviceExtension = (PSFFDISK_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
    IrpSp = IoGetCurrentIrpStackLocation(Irp);

    DPRINT("SffdiskReadWrite: %s Offset=0x%I64x Length=%lu\n",
           (IrpSp->MajorFunction == IRP_MJ_WRITE) ? "WRITE" : "READ",
           (ULONGLONG)IrpSp->Parameters.Read.ByteOffset.QuadPart,
           IrpSp->Parameters.Read.Length);

    Status = IoAcquireRemoveLock(&DeviceExtension->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    Irp->IoStatus.Information = 0;
    IsWrite = (IrpSp->MajorFunction == IRP_MJ_WRITE);

    if (!DeviceExtension->Present)
    {
        Status = STATUS_NO_MEDIA_IN_DEVICE;
        goto Complete;
    }

    if ((DeviceObject->Flags & DO_VERIFY_VOLUME) &&
        !(IrpSp->Flags & SL_OVERRIDE_VERIFY_VOLUME))
    {
        Status = STATUS_VERIFY_REQUIRED;
        goto Complete;
    }

    if (!DeviceExtension->MediaPresent)
    {
        InterlockedOr((PLONG)&DeviceObject->Flags, DO_VERIFY_VOLUME);
        Status = STATUS_NO_MEDIA_IN_DEVICE;
        goto Complete;
    }

    /*
     * Check write protection for write requests.
     */
    if (IsWrite && DeviceExtension->WriteProtected)
    {
        Status = STATUS_MEDIA_WRITE_PROTECTED;
        goto Complete;
    }

    ByteOffset = (ULONGLONG)IrpSp->Parameters.Read.ByteOffset.QuadPart;
    TransferLength = IrpSp->Parameters.Read.Length;

    /*
     * Zero-length transfers succeed immediately.
     */
    if (TransferLength == 0)
    {
        Status = STATUS_SUCCESS;
        Irp->IoStatus.Information = 0;
        goto Complete;
    }

    /*
     * Validate alignment: both offset and length must be sector-aligned.
     */
    if ((ByteOffset % DeviceExtension->BytesPerSector) != 0 ||
        (TransferLength % DeviceExtension->BytesPerSector) != 0)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Complete;
    }

    StartSector = ByteOffset / DeviceExtension->BytesPerSector;
    SectorCount = TransferLength / DeviceExtension->BytesPerSector;

    /*
     * Validate that the transfer does not exceed the card capacity.
     */
    if ((ULONGLONG)SectorCount > DeviceExtension->TotalSectors ||
        StartSector > DeviceExtension->TotalSectors - SectorCount)
    {
        Status = STATUS_NONEXISTENT_SECTOR;
        goto Complete;
    }

    LastSector = StartSector + SectorCount - 1;
    if (LastSector > MAXULONG ||
        (!DeviceExtension->HighCapacity &&
         LastSector > MAXULONG / DeviceExtension->BytesPerSector))
    {
        Status = STATUS_NONEXISTENT_SECTOR;
        goto Complete;
    }

    /*
     * Get the MDL provided by the I/O manager (we are a DO_DIRECT_IO device).
     */
    Mdl = Irp->MdlAddress;
    if (Mdl == NULL || MmGetMdlByteCount(Mdl) < TransferLength)
    {
        DPRINT1("SffdiskReadWrite: invalid MDL for %lu byte %s\n",
                TransferLength, IsWrite ? "write" : "read");
        Status = STATUS_INVALID_USER_BUFFER;
        goto Complete;
    }

    ChunkCount = (TransferLength - 1) / SFFDISK_MAX_TRANSFER_SIZE + 1;
    TransferSize = FIELD_OFFSET(SFFDISK_TRANSFER, Chunks) +
                   (SIZE_T)ChunkCount * sizeof(SFFDISK_CHUNK);
    Transfer = ExAllocatePoolWithTag(NonPagedPool, TransferSize, TAG_SFFDISK);
    if (Transfer == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Complete;
    }

    Status = SffdiskAcquireBusRequest(DeviceExtension, Irp, FALSE);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Transfer, TAG_SFFDISK);
        goto Complete;
    }

    RtlZeroMemory(Transfer, TransferSize);
    Transfer->DeviceExtension = DeviceExtension;
    Transfer->Irp = Irp;
    Transfer->Pending = 1;
    Transfer->ChunkCount = ChunkCount;

    /* The last chunk to end completes the IRP, perhaps before this returns */
    IoMarkIrpPending(Irp);

    for (Index = 0; Index < ChunkCount; Index++)
    {
        PSFFDISK_CHUNK Chunk = &Transfer->Chunks[Index];
        ULONG Offset = Index * SFFDISK_MAX_TRANSFER_SIZE;

        Chunk->Transfer = Transfer;
        Chunk->Offset = Offset;
        if (!SffdiskSubmitChunk(Chunk,
                                StartSector + Offset / DeviceExtension->BytesPerSector,
                                min(TransferLength - Offset, SFFDISK_MAX_TRANSFER_SIZE),
                                IsWrite))
        {
            break;
        }
    }

    SffdiskDereferenceTransfer(Transfer);
    return STATUS_PENDING;

Complete:
    Irp->IoStatus.Status = Status;
    IoReleaseRemoveLock(&DeviceExtension->RemoveLock, Irp);
    IoCompleteRequest(Irp, (NT_SUCCESS(Status) ? IO_DISK_INCREMENT : IO_NO_INCREMENT));

    return Status;
}
