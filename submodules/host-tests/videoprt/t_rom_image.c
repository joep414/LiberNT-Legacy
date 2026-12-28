/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The shadowed video ROM is read through the BIOS memory of the HAL, not from a user address
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/drivers/videoprt/videoprt.c"
#include <hostrt.h>
#include <stdlib.h>
#include <sys/mman.h>

#define SHADOW_ROM ((PVOID)0xC0000)

static KPROCESS Csrss;
static VP_STATUS ReadStatus;
static ULONG Reads, LastLength;

PEPROCESS NTAPI IoGetCurrentProcess(VOID)
{
    return (PEPROCESS)&Csrss;
}

PVOID NTAPI ExAllocatePool(POOL_TYPE PoolType, SIZE_T NumberOfBytes)
{
    return calloc(1, NumberOfBytes);
}

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    return calloc(1, NumberOfBytes);
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    free(P);
}

VOID NTAPI ExFreePool(PVOID P)
{
    free(P);
}

VP_STATUS NTAPI IntInt10ReadMemory(PVOID Context, USHORT Seg, USHORT Off, PVOID Buffer, ULONG Length)
{
    HOST_CHECK_MSG(Seg == 0xC000 && Off == 0, "the video ROM is read, not %04x:%04x", Seg, Off);
    Reads++;
    LastLength = Length;
    if (ReadStatus == NO_ERROR)
        RtlFillMemory(Buffer, Length, 0x55);
    return ReadStatus;
}

int main(void)
{
    PVIDEO_PORT_DEVICE_EXTENSION Adapter = calloc(1, sizeof(*Adapter) + 64);
    PUCHAR Decoy, Image;

    /* A user page at the address of the ROM, so that a read of it shows instead of crashing */
    Decoy = mmap(SHADOW_ROM, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (Decoy == SHADOW_ROM)
        RtlFillMemory(Decoy, 0x10000, 0xEE);

    Adapter->AdapterInterfaceType = Isa;
    CsrProcess = &Csrss;

    Image = VideoPortGetRomImage(Adapter->MiniPortDeviceExtension, NULL, 0, 512);
    HOST_CHECK_MSG(Image != NULL, "the ROM of an ISA adapter is found");
    HOST_CHECK_MSG(Image && Image[0] == 0x55 && Image[511] == 0x55, "the ROM image holds 0x%02x, not the ROM", Image ? Image[0] : 0);
    HOST_CHECK(Reads == 1 && LastLength == 512);

    Image = VideoPortGetRomImage(Adapter->MiniPortDeviceExtension, NULL, 0, 0x20000);
    HOST_CHECK_MSG(Image != NULL && LastLength == 0x10000, "a ROM read of 0x%x bytes leaves the ROM's 64 KB", LastLength);

    ReadStatus = ERROR_INVALID_PARAMETER;
    Image = VideoPortGetRomImage(Adapter->MiniPortDeviceExtension, NULL, 0, 512);
    HOST_CHECK_MSG(Image == NULL, "a ROM that cannot be read gives no image");

    free(Adapter);
    return HOST_CHECK_DONE();
}
