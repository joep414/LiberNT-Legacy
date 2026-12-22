/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The VESA miniport reports failed requests and never leaves its mode list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/drivers/miniport/vbe/vbemp.c"
#include <hostrt.h>
#include <stdlib.h>
#include <string.h>

#define MODES 3

static UCHAR LowMemory[0x100000];
static USHORT RefusedMode;
static ULONG Allocations, FailAllocation, Children;
static VP_STATUS MapStatus;
static UCHAR Dac[256][3];
static ULONG DacIndex, DacChannel;
static ULONG PaletteFirst, PaletteCount;

static const struct
{
    USHORT Number, Width, Height, Stride;
    UCHAR Bits;
    ULONG Base;
} Bios[MODES] = {
    {0x118, 1024, 768, 4096, 32, 0xE0000000},
    {0x101, 640, 480, 640, 8, 0xE0000000},
    {0x111, 640, 480, 1280, 16, 0xE0000000},
};

static PUCHAR Low(USHORT Seg, USHORT Off)
{
    return LowMemory + Seg * 16 + Off;
}

static VP_STATUS Int10Call(PVOID Context, PINT10_BIOS_ARGUMENTS Regs)
{
    PVBE_INFO Info;
    PVBE_MODEINFO Mode;
    PUSHORT List;
    ULONG i;

    switch (Regs->Eax)
    {
        case VBE_GET_CONTROLLER_INFORMATION:
            Info = (PVBE_INFO)Low(Regs->SegEs, Regs->Edi);
            memcpy(Info->Signature, "VESA", 4);
            Info->Version = 0x200;
            Info->VideoModePtr = 0xC0000100;
            List = (PUSHORT)Low(0xC000, 0x100);
            for (i = 0; i < MODES; i++)
                List[i] = Bios[i].Number;
            List[i] = 0xFFFF;
            break;
        case VBE_GET_MODE_INFORMATION:
            Mode = (PVBE_MODEINFO)Low(Regs->SegEs, Regs->Edi);
            memset(Mode, 0, sizeof(*Mode));
            for (i = 0; Bios[i].Number != Regs->Ecx; i++)
                HOST_CHECK(i + 1 < MODES);
            Mode->ModeAttributes = VBE_MODEATTR_LINEAR;
            Mode->XResolution = Bios[i].Width;
            Mode->YResolution = Bios[i].Height;
            Mode->BytesPerScanLine = Bios[i].Stride;
            Mode->BitsPerPixel = Bios[i].Bits;
            Mode->NumberOfPlanes = 1;
            Mode->MemoryModel = Bios[i].Bits == 8 ? VBE_MEMORYMODEL_PACKEDPIXEL : VBE_MEMORYMODEL_DIRECTCOLOR;
            Mode->PhysBasePtr = Bios[i].Base;
            break;
        case VBE_SET_VBE_MODE:
            Regs->Eax = Regs->Ebx == RefusedMode ? VBE_UNSUCCESSFUL : VBE_SUCCESS;
            return NO_ERROR;
        case VBE_SET_GET_PALETTE_DATA:
            PaletteFirst = Regs->Edx;
            PaletteCount = Regs->Ecx;
            break;
        default:
            HOST_CHECK_MSG(FALSE, "function %x", (unsigned)Regs->Eax);
    }
    Regs->Eax = VBE_SUCCESS;
    return NO_ERROR;
}

static VP_STATUS Int10Allocate(PVOID Context, PUSHORT Seg, PUSHORT Off, PULONG Length)
{
    *Seg = 0x2000;
    *Off = 0;
    return NO_ERROR;
}

static VP_STATUS Int10Read(PVOID Context, USHORT Seg, USHORT Off, PVOID Buffer, ULONG Length)
{
    memcpy(Buffer, Low(Seg, Off), Length);
    return NO_ERROR;
}

static VP_STATUS Int10Write(PVOID Context, USHORT Seg, USHORT Off, PVOID Buffer, ULONG Length)
{
    memcpy(Low(Seg, Off), Buffer, Length);
    return NO_ERROR;
}

VP_STATUS NTAPI VideoPortQueryServices(PVOID HwDeviceExtension, VIDEO_PORT_SERVICES ServicesType, PINTERFACE Interface)
{
    PVIDEO_PORT_INT10_INTERFACE Int10 = (PVIDEO_PORT_INT10_INTERFACE)Interface;

    HOST_CHECK(ServicesType == VideoPortServicesInt10);
    Int10->Int10AllocateBuffer = (PVOID)Int10Allocate;
    Int10->Int10ReadMemory = (PVOID)Int10Read;
    Int10->Int10WriteMemory = (PVOID)Int10Write;
    Int10->Int10CallBios = (PVOID)Int10Call;
    return NO_ERROR;
}

PVOID NTAPI VideoPortAllocatePool(PVOID HwDeviceExtension, VP_POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    if (FailAllocation && --FailAllocation == 0)
        return NULL;
    Allocations++;
    return calloc(1, NumberOfBytes);
}

VOID NTAPI VideoPortFreePool(PVOID HwDeviceExtension, PVOID Ptr)
{
    HOST_CHECK(Ptr != NULL);
    Allocations--;
    free(Ptr);
}

VP_STATUS NTAPI VideoPortMapMemory(PVOID HwDeviceExtension, PHYSICAL_ADDRESS PhysicalAddress, PULONG Length,
                                   PULONG InIoSpace, PVOID *VirtualAddress)
{
    if (MapStatus == NO_ERROR)
        *VirtualAddress = (PVOID)(ULONG_PTR)PhysicalAddress.QuadPart;
    return MapStatus;
}

VP_STATUS NTAPI VideoPortUnmapMemory(PVOID HwDeviceExtension, PVOID VirtualAddress, HANDLE ProcessHandle)
{
    return NO_ERROR;
}

VOID NTAPI VideoPortWritePortUchar(PUCHAR Port, UCHAR Value)
{
    if ((ULONG_PTR)Port == 0x3c8)
    {
        DacIndex = Value;
        DacChannel = 0;
        return;
    }
    HOST_CHECK((ULONG_PTR)Port == 0x3c9);
    Dac[DacIndex][DacChannel++] = Value;
}

BOOLEAN NTAPI VideoPortIsNoVesa(VOID) { return FALSE; }
VP_STATUS NTAPI VideoPortEnumerateChildren(PVOID HwDeviceExtension, PVOID Reserved) { Children++; return NO_ERROR; }
VOID NTAPI VideoPortZeroMemory(PVOID Destination, ULONG Length) { memset(Destination, 0, Length); }
VOID NTAPI VideoPortMoveMemory(PVOID Destination, PVOID Source, ULONG Length) { memmove(Destination, Source, Length); }
VOID VideoPortDebugPrint(VIDEO_DEBUG_LEVEL DebugPrintLevel, PSTR DebugMessage, ...) { }

ULONG NTAPI VideoPortCompareMemory(PVOID Source1, PVOID Source2, SIZE_T Length)
{
    ULONG i;

    for (i = 0; i < Length && ((PUCHAR)Source1)[i] == ((PUCHAR)Source2)[i]; i++)
        ;
    return i;
}

static VP_STATUS Request(PVBE_DEVICE_EXTENSION Ext, ULONG Code, PVOID In, ULONG InLength, PVOID Out, ULONG OutLength)
{
    STATUS_BLOCK Status = {{0}};
    VIDEO_REQUEST_PACKET Packet = {0};

    Packet.IoControlCode = Code;
    Packet.StatusBlock = &Status;
    Packet.InputBuffer = In;
    Packet.InputBufferLength = InLength;
    Packet.OutputBuffer = Out;
    Packet.OutputBufferLength = OutLength;
    HOST_CHECK(VBEStartIO(Ext, &Packet) == TRUE);
    return Status.Status;
}

static VP_STATUS SetMode(PVBE_DEVICE_EXTENSION Ext, ULONG Index)
{
    VIDEO_MODE Mode = {Index};

    return Request(Ext, IOCTL_VIDEO_SET_CURRENT_MODE, &Mode, sizeof(Mode), NULL, 0);
}

static ULONG CurrentWidth(PVBE_DEVICE_EXTENSION Ext)
{
    VIDEO_MODE_INFORMATION Mode;

    HOST_CHECK(Request(Ext, IOCTL_VIDEO_QUERY_CURRENT_MODE, NULL, 0, &Mode, sizeof(Mode)) == NO_ERROR);
    return Mode.VisScreenWidth;
}

int main(void)
{
    static VBE_DEVICE_EXTENSION Ext;
    VIDEO_MEMORY Memory = {NULL};
    VIDEO_MEMORY_INFORMATION Mapped;
    struct
    {
        VIDEO_CLUT Clut;
        ULONG More[3];
    } Palette;
    PULONG Written;
    ULONG i;

    for (i = 1; i <= 2; i++)
    {
        FailAllocation = i;
        memset(&Ext, 0, sizeof(Ext));
        HOST_CHECK(VBEInitialize(&Ext) == FALSE);
        HOST_CHECK(Allocations == 0);
        HOST_CHECK(Ext.ModeCount == 0);
    }

    FailAllocation = 0;
    memset(&Ext, 0, sizeof(Ext));
    HOST_CHECK(VBEInitialize(&Ext) == TRUE);
    HOST_CHECK(Children == 1);
    HOST_CHECK(Ext.ModeCount == MODES);
    HOST_CHECK(Ext.ModeInfo[0].BitsPerPixel == 8);
    HOST_CHECK(Ext.ModeInfo[2].BitsPerPixel == 32);

    HOST_CHECK(SetMode(&Ext, 2) == NO_ERROR);
    HOST_CHECK(CurrentWidth(&Ext) == 1024);
    HOST_CHECK(SetMode(&Ext, MODES) == ERROR_INVALID_PARAMETER);
    HOST_CHECK(CurrentWidth(&Ext) == 1024);

    RefusedMode = 0x111 | 0x4000;
    HOST_CHECK(SetMode(&Ext, 1) != NO_ERROR);
    HOST_CHECK(Ext.CurrentMode == 2);

    MapStatus = NO_ERROR;
    HOST_CHECK(Request(&Ext, IOCTL_VIDEO_MAP_VIDEO_MEMORY, &Memory, sizeof(Memory), &Mapped, sizeof(Mapped)) == NO_ERROR);
    HOST_CHECK(Mapped.FrameBufferLength == 4096 * 768);
    HOST_CHECK(Mapped.FrameBufferBase == (PVOID)(ULONG_PTR)0xE0000000);
    MapStatus = ERROR_NOT_ENOUGH_MEMORY;
    HOST_CHECK(Request(&Ext, IOCTL_VIDEO_MAP_VIDEO_MEMORY, &Memory, sizeof(Memory), &Mapped, sizeof(Mapped)) ==
               ERROR_NOT_ENOUGH_MEMORY);

    memset(&Palette, 0, sizeof(Palette));
    Palette.Clut.FirstEntry = 10;
    Palette.Clut.NumEntries = 3;
    for (i = 0; i < 3; i++)
    {
        Palette.Clut.LookupTable[i].RgbArray.Red = 1 + i;
        Palette.Clut.LookupTable[i].RgbArray.Green = 11 + i;
        Palette.Clut.LookupTable[i].RgbArray.Blue = 21 + i;
    }
    HOST_CHECK(Request(&Ext, IOCTL_VIDEO_SET_COLOR_REGISTERS, &Palette, sizeof(Palette), NULL, 0) == NO_ERROR);
    for (i = 0; i < 3; i++)
        HOST_CHECK(Dac[10 + i][0] == 1 + i && Dac[10 + i][1] == 11 + i && Dac[10 + i][2] == 21 + i);

    Ext.VbeInfo.Capabilities = 2;
    HOST_CHECK(Request(&Ext, IOCTL_VIDEO_SET_COLOR_REGISTERS, &Palette, sizeof(Palette), NULL, 0) == NO_ERROR);
    HOST_CHECK(PaletteFirst == 10 && PaletteCount == 3);
    Written = (PULONG)Low(Ext.TrampolineMemorySegment, Ext.TrampolineMemoryOffset);
    for (i = 0; i < 3; i++)
        HOST_CHECK(Written[i] == (((1 + i) << 16) | ((11 + i) << 8) | (21 + i)));

    return HOST_CHECK_DONE();
}
