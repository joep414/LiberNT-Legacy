/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The VGA miniport leaves extended modes, reports a failed mapping and loads palette entries where they belong
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/drivers/miniport/vga/vgamp.c"
#include <hostrt.h>
#include <string.h>

static VP_STATUS MapStatus;
static UCHAR Dac[256][3];
static VP_STATUS BiosStatus;
static ULONG DacIndex, DacChannel, DacWrites, ModeSets, BiosCalls;

VP_STATUS NTAPI VideoPortMapMemory(PVOID HwDeviceExtension, PHYSICAL_ADDRESS PhysicalAddress, PULONG Length,
                                   PULONG InIoSpace, PVOID *VirtualAddress)
{
    if (MapStatus == NO_ERROR)
        *VirtualAddress = (PVOID)(ULONG_PTR)PhysicalAddress.QuadPart;
    return MapStatus;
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
    DacWrites++;
}

VOID NTAPI VideoPortZeroMemory(PVOID Destination, ULONG Length) { memset(Destination, 0, Length); }

VP_STATUS NTAPI VideoPortInt10(PVOID HwDeviceExtension, PVIDEO_X86_BIOS_ARGUMENTS BiosArguments)
{
    HOST_CHECK(BiosArguments->Eax == 3 && BiosArguments->Ebx == 0);
    HOST_CHECK(BiosCalls == ModeSets);
    BiosCalls++;
    return BiosStatus;
}

VOID InitVGAMode(VOID) { ModeSets++; }
VOID VideoPortDebugPrint(VIDEO_DEBUG_LEVEL DebugPrintLevel, PSTR DebugMessage, ...) { }

static VP_STATUS Request(ULONG Code, PVOID In, ULONG InLength, PVOID Out, ULONG OutLength)
{
    STATUS_BLOCK Status = {{0}};
    VIDEO_REQUEST_PACKET Packet = {0};

    Packet.IoControlCode = Code;
    Packet.StatusBlock = &Status;
    Packet.InputBuffer = In;
    Packet.InputBufferLength = InLength;
    Packet.OutputBuffer = Out;
    Packet.OutputBufferLength = OutLength;
    HOST_CHECK(VGAStartIO(NULL, &Packet) == TRUE);
    return Status.Status;
}

int main(void)
{
    VIDEO_MODE Mode = {2};
    VIDEO_MEMORY Memory = {NULL};
    VIDEO_MEMORY_INFORMATION Mapped;
    struct
    {
        VIDEO_CLUT Clut;
        ULONG More[255];
    } Palette;
    ULONG i;

    HOST_CHECK(Request(IOCTL_VIDEO_SET_CURRENT_MODE, &Mode, sizeof(Mode), NULL, 0) == NO_ERROR);
    HOST_CHECK(ModeSets == 1 && BiosCalls == 1);
    BiosStatus = ERROR_INVALID_PARAMETER;
    HOST_CHECK(Request(IOCTL_VIDEO_SET_CURRENT_MODE, &Mode, sizeof(Mode), NULL, 0) == NO_ERROR);
    HOST_CHECK(ModeSets == 2 && BiosCalls == 2);
    Mode.RequestedMode = 3;
    HOST_CHECK(Request(IOCTL_VIDEO_SET_CURRENT_MODE, &Mode, sizeof(Mode), NULL, 0) != NO_ERROR);
    HOST_CHECK(ModeSets == 2 && BiosCalls == 2);

    HOST_CHECK(Request(IOCTL_VIDEO_MAP_VIDEO_MEMORY, &Memory, sizeof(Memory), &Mapped, sizeof(Mapped)) == NO_ERROR);
    HOST_CHECK(Mapped.FrameBufferBase == (PVOID)(ULONG_PTR)0xA0000);
    MapStatus = ERROR_NOT_ENOUGH_MEMORY;
    HOST_CHECK(Request(IOCTL_VIDEO_MAP_VIDEO_MEMORY, &Memory, sizeof(Memory), &Mapped, sizeof(Mapped)) ==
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
    HOST_CHECK(Request(IOCTL_VIDEO_SET_COLOR_REGISTERS, &Palette, sizeof(Palette), NULL, 0) == NO_ERROR);
    HOST_CHECK(DacWrites == 9);
    for (i = 0; i < 3; i++)
        HOST_CHECK(Dac[10 + i][0] == 1 + i && Dac[10 + i][1] == 11 + i && Dac[10 + i][2] == 21 + i);

    DacWrites = 0;
    Palette.Clut.FirstEntry = 1;
    Palette.Clut.NumEntries = 256;
    HOST_CHECK(Request(IOCTL_VIDEO_SET_COLOR_REGISTERS, &Palette, sizeof(Palette), NULL, 0) != NO_ERROR);
    HOST_CHECK(DacWrites == 0);

    return HOST_CHECK_DONE();
}
