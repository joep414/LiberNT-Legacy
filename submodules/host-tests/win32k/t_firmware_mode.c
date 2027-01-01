/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An XDDM display without stored settings starts in the resolution the firmware left
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include "subsystems/win/win32k/gdi/eng/ldevobj.c"
#include <hostrt.h>

typedef struct _TESTMODE
{
    ULONG Width, Height, Depth;
} TESTMODE;

static const TESTMODE ByDepth[] = { { 1024, 768, 32 }, { 1280, 1024, 32 }, { 1024, 768, 16 }, { 1280, 1024, 16 },
                                    { 1024, 768, 8 }, { 1280, 1024, 8 }, { 1920, 1200, 8 } };
static const TESTMODE BySize[] = { { 1024, 768, 8 }, { 1024, 768, 16 }, { 1024, 768, 32 }, { 1920, 1200, 8 }, { 1920, 1200, 16 } };
static const TESTMODE Shallow[] = { { 1280, 1024, 32 }, { 1024, 768, 16 }, { 1024, 768, 8 }, { 1920, 1200, 8 } };

static DEVMODEW Saved;
static SIZEL Firmware, Driver;
static BOOL AskedWddm;

NTSTATUS
EngpGetDisplayDriverParameters(PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm)
{
    *pdm = Saved;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI
InbvGetGopFrameBufferInfo(PLOADER_PARAMETER_FRAMEBUFFER FrameBufferInfo)
{
    if (Firmware.cx < 0)
        return FALSE;
    RtlZeroMemory(FrameBufferInfo, sizeof(*FrameBufferInfo));
    FrameBufferInfo->HorizontalResolution = Firmware.cx;
    FrameBufferInfo->VerticalResolution = Firmware.cy;
    return TRUE;
}

DWORD APIENTRY
EngDeviceIoControl(HANDLE Device, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    PVIDEO_MODE_INFORMATION Mode = Out;

    HOST_CHECK(Code == IOCTL_VIDEO_QUERY_CURRENT_MODE && OutSize == sizeof(*Mode));
    HOST_CHECK_MSG(AskedWddm, "an XDDM driver without a mode was asked for its current one");
    *Returned = 0;
    if (Driver.cx == 0)
        return ERROR_NOT_READY;
    RtlZeroMemory(Mode, sizeof(*Mode));
    Mode->VisScreenWidth = Driver.cx;
    Mode->VisScreenHeight = Driver.cy;
    *Returned = sizeof(*Mode);
    return ERROR_SUCCESS;
}

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }

static VOID
Set(LONG FirmwareWidth, LONG FirmwareHeight, LONG DriverWidth, LONG DriverHeight, ULONG SavedWidth, ULONG SavedHeight, ULONG SavedDepth)
{
    Firmware = (SIZEL){ FirmwareWidth, FirmwareHeight };
    Driver = (SIZEL){ DriverWidth, DriverHeight };
    RtlZeroMemory(&Saved, sizeof(Saved));
    Saved.dmPelsWidth = SavedWidth;
    Saved.dmPelsHeight = SavedHeight;
    Saved.dmBitsPerPel = SavedDepth;
}

static VOID
Check(const char *Case, const TESTMODE *Modes, ULONG Count, BOOL Wddm, const TESTMODE *Request, ULONG Width, ULONG Height, ULONG Depth)
{
    DEVMODEW List[RTL_NUMBER_OF(ByDepth)], Asked, *Selected = NULL;
    DEVMODEENTRY Entries[RTL_NUMBER_OF(ByDepth)] = { 0 };
    DEVMODEINFO Listed = { 0 };
    GRAPHICS_DEVICE Device = { 0 };
    ULONG i;

    RtlZeroMemory(List, sizeof(List));
    for (i = 0; i < Count; i++)
    {
        List[i].dmSize = sizeof(DEVMODEW);
        List[i].dmPelsWidth = Modes[i].Width;
        List[i].dmPelsHeight = Modes[i].Height;
        List[i].dmBitsPerPel = Modes[i].Depth;
        List[i].dmDisplayFrequency = 60;
        Entries[i].pdm = &List[i];
    }
    Device.pdevmodeInfo = &Listed;
    Device.pDevModeList = Entries;
    Device.cDevModes = Count;
    Device.WddmDevice = AskedWddm = Wddm;
    RtlZeroMemory(&Asked, sizeof(Asked));
    Asked.dmSize = sizeof(Asked);
    if (Request != NULL)
    {
        Asked.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
        Asked.dmPelsWidth = Request->Width;
        Asked.dmPelsHeight = Request->Height;
        Asked.dmBitsPerPel = Request->Depth;
    }
    HOST_CHECK_MSG(LDEVOBJ_bProbeAndCaptureDevmode(&Device, &Asked, &Selected, Request == NULL), "%s", Case);
    if (Selected == NULL)
        return;
    HOST_CHECK_MSG(Selected->dmPelsWidth == Width && Selected->dmPelsHeight == Height && Selected->dmBitsPerPel == Depth,
                   "%s: %ux%ux%u, not %ux%ux%u", Case, (ULONG)Selected->dmPelsWidth, (ULONG)Selected->dmPelsHeight,
                   (ULONG)Selected->dmBitsPerPel, Width, Height, Depth);
    ExFreePoolWithTag(Selected, GDITAG_DEVMODE);
}

int
main(void)
{
    static const TESTMODE Larger = { 1280, 1024, 32 };

    Set(1024, 768, 0, 0, 0, 0, 0);
    Check("modes listed by depth", ByDepth, RTL_NUMBER_OF(ByDepth), FALSE, NULL, 1024, 768, 32);
    Check("modes listed by size", BySize, RTL_NUMBER_OF(BySize), FALSE, NULL, 1024, 768, 32);
    Check("the firmware size only at a lower depth", Shallow, RTL_NUMBER_OF(Shallow), FALSE, NULL, 1024, 768, 16);
    Check("a requested mode", ByDepth, RTL_NUMBER_OF(ByDepth), FALSE, &Larger, 1280, 1024, 32);
    Check("a WDDM display", ByDepth, RTL_NUMBER_OF(ByDepth), TRUE, NULL, 1920, 1200, 8);
    Set(1000, 750, 0, 0, 0, 0, 0);
    Check("a firmware size the driver lacks", ByDepth, RTL_NUMBER_OF(ByDepth), FALSE, NULL, 1024, 768, 32);
    Set(1024, 768, 0, 0, 0, 0, 16);
    Check("only a stored depth", ByDepth, RTL_NUMBER_OF(ByDepth), FALSE, NULL, 1024, 768, 16);
    Set(1024, 768, 0, 0, 1280, 1024, 16);
    Check("stored settings", ByDepth, RTL_NUMBER_OF(ByDepth), FALSE, NULL, 1280, 1024, 16);
    Set(1024, 768, 1920, 1200, 0, 0, 0);
    Check("the firmware before the current mode of the driver", ByDepth, RTL_NUMBER_OF(ByDepth), FALSE, NULL, 1024, 768, 32);
    Set(-1, -1, 0, 0, 0, 0, 0);
    Check("no firmware framebuffer", ByDepth, RTL_NUMBER_OF(ByDepth), FALSE, NULL, 1920, 1200, 8);
    Set(0, 768, 0, 0, 0, 0, 0);
    Check("a firmware framebuffer without a width", ByDepth, RTL_NUMBER_OF(ByDepth), FALSE, NULL, 1920, 1200, 8);
    Set(1024, 0, 0, 0, 0, 0, 0);
    Check("a firmware framebuffer without a height", ByDepth, RTL_NUMBER_OF(ByDepth), FALSE, NULL, 1920, 1200, 8);
    Set(-1, -1, 1280, 1024, 0, 0, 32);
    Check("the current mode of a WDDM driver", ByDepth, RTL_NUMBER_OF(ByDepth), TRUE, NULL, 1280, 1024, 32);
    Check("no firmware framebuffer and a stored depth", ByDepth, RTL_NUMBER_OF(ByDepth), FALSE, NULL, 1280, 1024, 32);
    return HOST_CHECK_DONE();
}
