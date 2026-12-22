/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     win32k loads the VGA driver before it looks for displays in VGA mode, and only then
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/display.c"
#include <hostrt.h>

#define BASE_VIDEO_KEY L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\GraphicsDrivers\\BaseVideo"
#define VGA_SERVICE    L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\VgaSave"

static BOOLEAN BaseVideo, ProviderWithoutHandOver;
static NTSTATUS LoadStatus;
static ULONG VgaLoads, OtherLoads, Updates, VgaLoadsAtUpdate, OpenKeys;
static BOOL BaseVideoAtUpdate;

static PROCESSINFO Process;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID)
{
    return &Process;
}

NTSTATUS NTAPI RegOpenKey(LPCWSTR pwszKeyName, PHKEY phkey)
{
    HOST_CHECK(!wcscmp(pwszKeyName, BASE_VIDEO_KEY));
    if (!BaseVideo)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *phkey = (HKEY)1;
    OpenKeys++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    OpenKeys--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwLoadDriver(PUNICODE_STRING DriverServiceName)
{
    static const UNICODE_STRING Vga = RTL_CONSTANT_STRING(VGA_SERVICE);

    HOST_CHECK(OpenKeys == 0);
    if (DriverServiceName->Length == Vga.Length && !memcmp(DriverServiceName->Buffer, Vga.Buffer, Vga.Length))
        VgaLoads++;
    else
        OtherLoads++;
    return LoadStatus;
}

BOOLEAN WddmBridgeIsProviderBound(VOID)
{
    return ProviderWithoutHandOver;
}

BOOLEAN WddmHandOverIsActive(VOID)
{
    return FALSE;
}

NTSTATUS EngpUpdateGraphicsDeviceList(VOID)
{
    Updates++;
    VgaLoadsAtUpdate = VgaLoads;
    BaseVideoAtUpdate = gbBaseVideo;
    return STATUS_UNSUCCESSFUL;
}

static VOID Run(const char *Case, BOOLEAN VgaMode, NTSTATUS Status, BOOLEAN Firmware)
{
    BaseVideo = VgaMode;
    LoadStatus = Status;
    ProviderWithoutHandOver = Firmware;
    VgaLoads = OtherLoads = Updates = VgaLoadsAtUpdate = 0;
    gbBaseVideo = !VgaMode;

    HOST_CHECK_MSG(InitVideo() == STATUS_UNSUCCESSFUL, "%s: InitVideo returns the status of the search", Case);
    HOST_CHECK_MSG(Updates == 1, "%s: %u searches for displays", Case, Updates);
    HOST_CHECK_MSG(gbBaseVideo == VgaMode && BaseVideoAtUpdate == VgaMode, "%s: VGA mode is %d", Case, gbBaseVideo);
    HOST_CHECK_MSG(VgaLoads == VgaMode, "%s: the VGA driver was loaded %u times", Case, VgaLoads);
    HOST_CHECK_MSG(VgaLoadsAtUpdate == VgaLoads, "%s: the VGA driver was loaded after the search", Case);
    HOST_CHECK_MSG(OtherLoads == Firmware, "%s: %u other drivers were loaded", Case, OtherLoads);
    HOST_CHECK_MSG(OpenKeys == 0, "%s: a key stays open", Case);
}

int main(void)
{
    Run("normal mode", FALSE, STATUS_SUCCESS, FALSE);
    Run("normal mode on the firmware display", FALSE, STATUS_SUCCESS, TRUE);
    Run("VGA mode", TRUE, STATUS_SUCCESS, FALSE);
    Run("VGA mode on the firmware display", TRUE, STATUS_SUCCESS, TRUE);
    Run("VGA mode with the driver loaded", TRUE, STATUS_IMAGE_ALREADY_LOADED, FALSE);
    Run("VGA mode without the driver", TRUE, STATUS_OBJECT_NAME_NOT_FOUND, FALSE);
    return HOST_CHECK_DONE();
}
