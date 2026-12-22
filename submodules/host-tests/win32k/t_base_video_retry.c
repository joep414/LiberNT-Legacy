/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A desktop that cannot use any display retries on the VGA driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/winsta.c"
#include <hostrt.h>

BOOL gbBaseVideo;
PMDEVOBJ gpmdev;
HDC ScreenDeviceContext;

static BOOLEAN DisplayWorks;
static ULONG VgaLoads, Updates, ModeSets;

static PROCESSINFO Process;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID)
{
    return &Process;
}

VOID UserLoadVgaDriver(VOID)
{
    HOST_CHECK(ModeSets == 1);
    VgaLoads++;
}

NTSTATUS EngpUpdateGraphicsDeviceList(VOID)
{
    static const BOOL Expected[] = { FALSE, TRUE, FALSE };

    HOST_CHECK(Updates < RTL_NUMBER_OF(Expected) && gbBaseVideo == Expected[Updates]);
    if (gbBaseVideo && !DisplayWorks)
        HOST_CHECK_MSG(VgaLoads == 1, "the VGA driver was loaded %u times before the second search", VgaLoads);
    Updates++;
    return STATUS_SUCCESS;
}

LONG APIENTRY PDEVOBJ_lChangeDisplaySettings(PUNICODE_STRING pustrDeviceName, PDEVMODEW RequestedMode, PMDEVOBJ pmdevOld, PMDEVOBJ *ppmdevNew,
                                             BOOL bSearchClosestMode)
{
    ModeSets++;
    return DisplayWorks || (gbBaseVideo && VgaLoads) ? DISP_CHANGE_SUCCESSFUL : DISP_CHANGE_FAILED;
}

HDC FASTCALL IntGdiCreateDC(PUNICODE_STRING Driver, PUNICODE_STRING pustrDevice, PVOID pUMdhpdev, CONST PDEVMODEW pdmInit, BOOL CreateAsIC)
{
    return NULL;
}

VOID FASTCALL IntDestroyPrimarySurface(VOID)
{
}

static VOID Run(const char *Case, BOOLEAN Works, BOOLEAN VgaMode)
{
    DisplayWorks = Works;
    gbBaseVideo = VgaMode;
    VgaLoads = Updates = ModeSets = 0;

    co_IntInitializeDesktopGraphics();
    HOST_CHECK_MSG(VgaLoads == !Works, "%s: the VGA driver was loaded %u times", Case, VgaLoads);
    HOST_CHECK_MSG(ModeSets == (Works ? 1 : 2), "%s: %u mode changes", Case, ModeSets);
    HOST_CHECK_MSG(Updates == (Works ? 1 : 3), "%s: %u searches for displays", Case, Updates);
    HOST_CHECK_MSG(gbBaseVideo == VgaMode, "%s: VGA mode is %d", Case, gbBaseVideo);
}

int main(void)
{
    Run("a display that works", TRUE, FALSE);
    Run("no display that works", FALSE, FALSE);
    return HOST_CHECK_DONE();
}
