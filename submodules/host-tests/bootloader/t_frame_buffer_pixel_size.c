/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The loader only hands over a frame buffer with 32 bits for each pixel, and changes the mode to get one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bootloader/uefi/platform.c"
#include <hostrt.h>

#define FAKE_MODES 3
#define FAKE_BASE  0x90000000

EFI_SYSTEM_TABLE *GlobalSystemTable;
EFI_HANDLE GlobalImageHandle;

typedef struct _FAKE_MODE
{
    UINT32 Width, Height, PixelSize;
    EFI_GRAPHICS_PIXEL_FORMAT Format;
    EFI_PIXEL_BITMASK Masks;
} FAKE_MODE;

#define MODE_24(Width, Height)    { Width, Height, 3, PixelBitMask, { 0xFF0000, 0xFF00, 0xFF, 0 } }
#define MODE_16(Width, Height)    { Width, Height, 2, PixelBitMask, { 0xF800, 0x07E0, 0x001F, 0 } }
#define MODE_32(Width, Height)    { Width, Height, 4, PixelBlueGreenRedReserved8BitPerColor, { 0 } }
#define MODE_MASK32(Width, Height) { Width, Height, 4, PixelBitMask, { 0xFF0000, 0xFF00, 0xFF, 0xFF000000 } }
/* Firmware that leaves the unused byte out of the masks */
#define MODE_BARE32(Width, Height) { Width, Height, 4, PixelBitMask, { 0xFF0000, 0xFF00, 0xFF, 0 } }

static EFI_GRAPHICS_OUTPUT_PROTOCOL Gop;
static EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE GopMode;
static EFI_GRAPHICS_OUTPUT_MODE_INFORMATION GopInfo;
static EFI_EDID_ACTIVE_PROTOCOL Edid;
static UINT8 EdidBlock[FW_EDID_BLOCK_SIZE];
static const FAKE_MODE *Modes;
static UINT32 RefusedMode;
static int Allocations;

static void Describe(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info, const FAKE_MODE *Mode)
{
    memset(Info, 0, sizeof(*Info));
    Info->HorizontalResolution = Info->PixelsPerScanLine = Mode->Width;
    Info->VerticalResolution = Mode->Height;
    Info->PixelFormat = Mode->Format;
    Info->PixelInformation = Mode->Masks;
}

static EFI_STATUS EFIAPI QueryMode(EFI_GRAPHICS_OUTPUT_PROTOCOL *This, UINT32 Mode, UINTN *Size,
                                   EFI_GRAPHICS_OUTPUT_MODE_INFORMATION **Info)
{
    HOST_CHECK(Mode < FAKE_MODES);
    *Info = malloc(sizeof(**Info));
    *Size = sizeof(**Info);
    Describe(*Info, &Modes[Mode]);
    Allocations++;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI SetMode(EFI_GRAPHICS_OUTPUT_PROTOCOL *This, UINT32 Mode)
{
    if (Mode == RefusedMode)
        return EFI_DEVICE_ERROR;
    GopMode.Mode = Mode;
    Describe(&GopInfo, &Modes[Mode]);
    GopMode.FrameBufferBase = FAKE_BASE;
    GopMode.FrameBufferSize = Modes[Mode].Width * Modes[Mode].Height * Modes[Mode].PixelSize;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI LocateProtocol(EFI_GUID *Guid, VOID *Registration, VOID **Interface)
{
    *Interface = &Gop;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI HandleProtocol(EFI_HANDLE Handle, EFI_GUID *Guid, VOID **Interface)
{
    if (Guid == &FwGraphicsOutputGuid)
        *Interface = &Gop;
    else if (Guid == &FwEdidActiveGuid && Edid.Edid)
        *Interface = &Edid;
    else
        return EFI_NOT_FOUND;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI LocateHandleBuffer(EFI_LOCATE_SEARCH_TYPE Type, EFI_GUID *Guid, VOID *Key, UINTN *Count,
                                            EFI_HANDLE **Handles)
{
    if (Guid != &FwGraphicsOutputGuid)
        return EFI_NOT_FOUND;
    *Handles = malloc(sizeof(**Handles));
    **Handles = &Gop;
    *Count = 1;
    Allocations++;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI FreePool(VOID *Buffer)
{
    free(Buffer);
    Allocations--;
    return EFI_SUCCESS;
}

/* EDID 1.4 with this size as its first, and so its preferred, timing */
static void DescribeMonitor(UINT32 Width, UINT32 Height)
{
    UINT8 Sum = 0;
    int i;

    memset(EdidBlock, 0, sizeof(EdidBlock));
    memset(&EdidBlock[1], 0xFF, 6);
    EdidBlock[FW_EDID_VERSION_OFFSET] = 1;
    EdidBlock[FW_EDID_REVISION_OFFSET] = 4;
    EdidBlock[FW_EDID_TIMING_OFFSET] = 1;
    EdidBlock[FW_EDID_TIMING_OFFSET + 2] = (UINT8)Width;
    EdidBlock[FW_EDID_TIMING_OFFSET + 4] = (UINT8)((Width >> 4) & 0xF0);
    EdidBlock[FW_EDID_TIMING_OFFSET + 5] = (UINT8)Height;
    EdidBlock[FW_EDID_TIMING_OFFSET + 7] = (UINT8)((Height >> 4) & 0xF0);
    for (i = 0; i < FW_EDID_BLOCK_SIZE - 1; i++)
        Sum = (UINT8)(Sum + EdidBlock[i]);
    EdidBlock[FW_EDID_BLOCK_SIZE - 1] = (UINT8)(0x100 - Sum);
    Edid.SizeOfEdid = sizeof(EdidBlock);
    Edid.Edid = EdidBlock;
}

static void Start(const FAKE_MODE *Offered)
{
    Modes = Offered;
    RefusedMode = FAKE_MODES;
    Edid.Edid = NULL;
    GopMode.MaxMode = FAKE_MODES;
    SetMode(&Gop, 0);
}

/* The loader ends in mode Mode and hands over its frame buffer, or hands over none */
static void Expect(const char *What, UINT32 Mode, BOOLEAN Usable)
{
    CM_FRAMEBUF_DEVICE_DATA Data;
    ULONGLONG Base = 0;
    ULONG Size = 0;
    BOOLEAN Found = FwGetFrameBuffer(&Data, &Base, &Size);

    HOST_CHECK_MSG(Found == Usable, "%s: found %d", What, Found);
    HOST_CHECK_MSG(GopMode.Mode == Mode, "%s: mode %u", What, GopMode.Mode);
    HOST_CHECK_MSG(Allocations == 0, "%s: %d buffers left", What, Allocations);
    if (Found)
    {
        HOST_CHECK_MSG(Base == FAKE_BASE && Data.ScreenWidth == Modes[Mode].Width && Data.ScreenHeight == Modes[Mode].Height &&
                       Data.BitsPerPixel == 32 && (ULONGLONG)Data.PixelsPerScanLine * Data.ScreenHeight * 4 <= Size,
                       "%s: %ux%u, %u bytes", What, Data.ScreenWidth, Data.ScreenHeight, Size);
    }
}

int main(void)
{
    static const FAKE_MODE Listed24First[FAKE_MODES] = { MODE_24(1600, 1200), MODE_32(800, 600), MODE_32(1600, 1200) };
    static const FAKE_MODE Masks[FAKE_MODES] = { MODE_16(1024, 768), MODE_24(1024, 768), MODE_MASK32(1024, 768) };
    static const FAKE_MODE Only24[FAKE_MODES] = { MODE_24(1024, 768), MODE_24(800, 600), MODE_32(800, 600) };
    static const FAKE_MODE Own32[FAKE_MODES] = { MODE_MASK32(1024, 768), MODE_24(1024, 768), MODE_32(1024, 768) };
    static const FAKE_MODE Bare32[FAKE_MODES] = { MODE_BARE32(1024, 768), MODE_BARE32(800, 600), MODE_BARE32(640, 480) };
    static const FAKE_MODE Raise[FAKE_MODES] = { MODE_32(640, 480), MODE_24(1024, 768), MODE_32(1024, 768) };
    static const FAKE_MODE Raise24[FAKE_MODES] = { MODE_24(640, 480), MODE_24(1024, 768), MODE_32(640, 480) };
    EFI_BOOT_SERVICES BootServices;
    EFI_SYSTEM_TABLE SystemTable;

    memset(&BootServices, 0, sizeof(BootServices));
    memset(&SystemTable, 0, sizeof(SystemTable));
    BootServices.LocateProtocol = LocateProtocol;
    BootServices.HandleProtocol = HandleProtocol;
    BootServices.LocateHandleBuffer = LocateHandleBuffer;
    BootServices.FreePool = FreePool;
    SystemTable.BootServices = &BootServices;
    GlobalSystemTable = &SystemTable;
    Gop.QueryMode = QueryMode;
    Gop.SetMode = SetMode;
    Gop.Mode = &GopMode;
    GopMode.Info = &GopInfo;

    Start(Listed24First);
    Expect("24 bits, with a 32-bit mode of the size", 2, TRUE);

    Start(Masks);
    Expect("16 bits, with a 32-bit mode of the size", 2, TRUE);

    Start(Only24);
    Expect("24 bits, without a 32-bit mode of the size", 0, FALSE);

    Start(Listed24First);
    RefusedMode = 2;
    Expect("24 bits, and the firmware refuses the 32-bit mode", 0, FALSE);

    Start(Own32);
    Expect("32 bits described by masks", 0, TRUE);

    Start(Bare32);
    Expect("32 bits described by masks without the unused byte", 0, TRUE);

    Start(Raise);
    DescribeMonitor(1024, 768);
    Expect("the size of the monitor in 24 and in 32 bits", 2, TRUE);

    Start(Raise24);
    DescribeMonitor(1024, 768);
    Expect("the size of the monitor in 24 bits only", 2, TRUE);

    return HOST_CHECK_DONE();
}
