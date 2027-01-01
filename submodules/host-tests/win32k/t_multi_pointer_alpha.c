/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A desktop across several displays takes pointers with alpha only if each display does
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/multidisp.c"
#include <hostrt.h>

PVOID APIENTRY EngAllocMem(ULONG Flags, ULONG Size, ULONG Tag) { return ExAllocatePoolZero(PagedPool, Size, Tag); }
VOID APIENTRY EngFreeMem(PVOID Memory) { ExFreePool(Memory); }
BOOL PDEVOBJ_bIsScaled(PPDEVOBJ ppdev) { return FALSE; }

static VOID
Run(FLONG First, FLONG Second, BOOL Expected)
{
    static PDEVOBJ Pdev[2];
    struct { MDEVOBJ Mdev; MDEVDISPLAY Displays[2]; } Desktop;
    DEVMODEW Mode[2];
    GDIINFO GdiInfo;
    DEVINFO DevInfo;
    PMULTIDEV Device;
    ULONG i;

    RtlZeroMemory(Pdev, sizeof(Pdev));
    RtlZeroMemory(&Desktop, sizeof(Desktop));
    RtlZeroMemory(Mode, sizeof(Mode));
    Desktop.Mdev.cDev = 2;
    for (i = 0; i < 2; i++)
    {
        Mode[i].dmFields = DM_POSITION;
        Mode[i].dmPosition.x = i * 800;
        Pdev[i].pdmwDev = &Mode[i];
        Pdev[i].gdiinfo.ulHorzRes = 800;
        Pdev[i].gdiinfo.ulVertRes = 600;
        Pdev[i].devinfo.iDitherFormat = BMF_32BPP;
        Pdev[i].devinfo.flGraphicsCaps2 = GCAPS2_SYNCFLUSH | (i == 0 ? First : Second);
        Desktop.Mdev.dev[i].ppdev = &Pdev[i];
    }
    Device = (PMULTIDEV)MultiEnablePDEV((PDEVMODEW)&Desktop.Mdev, NULL, 0, NULL, sizeof(GdiInfo), (PULONG)&GdiInfo,
                                        sizeof(DevInfo), &DevInfo, NULL, NULL, NULL);
    HOST_CHECK(Device != NULL);
    HOST_CHECK_MSG(!!(DevInfo.flGraphicsCaps2 & GCAPS2_ALPHACURSOR) == Expected, "%#x and %#x give %#x", (unsigned)First, (unsigned)Second,
                   (unsigned)DevInfo.flGraphicsCaps2);
    HOST_CHECK(DevInfo.flGraphicsCaps2 & GCAPS2_SYNCFLUSH);
}

int
main(void)
{
    Run(GCAPS2_ALPHACURSOR, GCAPS2_ALPHACURSOR, TRUE);
    Run(GCAPS2_ALPHACURSOR, 0, FALSE);
    Run(0, GCAPS2_ALPHACURSOR, FALSE);
    Run(0, 0, FALSE);
    return HOST_CHECK_DONE();
}
