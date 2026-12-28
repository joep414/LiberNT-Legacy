/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DirectDraw state of XDDM display devices
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "devbmp.h"
#include "ddobj.h"

DBG_DEFAULT_CHANNEL(EngDev);

static
BOOLEAN
DDRAW_bQueryDriver(
    _In_ PPDEVOBJ ppdev,
    _Inout_ PENGDIRECTDRAW pdd)
{
    DWORD cHeaps = 0, cFourCC = 0;

    if (!ppdev->pfn.GetDirectDrawInfo(ppdev->dhpdev, &pdd->ddHalInfo, &cHeaps, NULL, &cFourCC, NULL))
        return FALSE;
    if (cHeaps > MAXUSHORT || cFourCC > MAXUSHORT)
        return FALSE;

    if (cHeaps != 0)
    {
        pdd->pvmList = ExAllocatePoolZero(PagedPool, cHeaps * sizeof(*pdd->pvmList), GDITAG_VIDMEM);
        if (pdd->pvmList == NULL)
            return FALSE;
    }
    if (cFourCC != 0)
    {
        pdd->pdwFourCC = ExAllocatePoolZero(PagedPool, cFourCC * sizeof(*pdd->pdwFourCC), GDITAG_VIDMEM);
        if (pdd->pdwFourCC == NULL)
            return FALSE;
    }

    pdd->cHeaps = cHeaps;
    pdd->cFourCC = cFourCC;
    RtlZeroMemory(&pdd->ddHalInfo, sizeof(pdd->ddHalInfo));
    if (!ppdev->pfn.GetDirectDrawInfo(ppdev->dhpdev, &pdd->ddHalInfo, &cHeaps, pdd->pvmList, &cFourCC,
                                      pdd->pdwFourCC))
    {
        pdd->cHeaps = 0;
        return FALSE;
    }
    pdd->cHeaps = min(pdd->cHeaps, cHeaps);
    pdd->cFourCC = min(pdd->cFourCC, cFourCC);
    return TRUE;
}

static
VOID
DDRAW_vDelete(
    _Inout_ PENGDIRECTDRAW pdd)
{
    DWORD i;

    for (i = 0; i < pdd->cHeaps; i++)
        VIDMEM_vDeleteHeap(&pdd->pvmList[i]);
    if (pdd->pvmList != NULL)
        ExFreePoolWithTag(pdd->pvmList, GDITAG_VIDMEM);
    if (pdd->pdwFourCC != NULL)
        ExFreePoolWithTag(pdd->pdwFourCC, GDITAG_VIDMEM);
    ExFreePoolWithTag(pdd, GDITAG_VIDMEM);
}

VOID
DDRAW_vAttachDevice(
    _Inout_ PPDEVOBJ ppdev)
{
    PENGDIRECTDRAW pdd;
    DWORD i;

    ASSERT(ppdev != NULL);
    ASSERT(ppdev->pDirectDraw == NULL);

    if (ppdev->pldev->ldevtype != LDEV_DEVICE_DISPLAY ||
        ppdev->pfn.GetDirectDrawInfo == NULL ||
        !EngpAccelLevelAllowsDirectDraw(ppdev->dwAccelerationLevel))
    {
        return;
    }

    pdd = ExAllocatePoolZero(PagedPool, sizeof(*pdd), GDITAG_VIDMEM);
    if (pdd == NULL)
        return;

    pdd->ppdev = ppdev;
    pdd->ddGlobal.dhpdev = ppdev->dhpdev;
    if (!DDRAW_bQueryDriver(ppdev, pdd))
    {
        DDRAW_vDelete(pdd);
        return;
    }

    for (i = 0; i < pdd->cHeaps; i++)
    {
        if (!VIDMEM_bInitializeHeap(&pdd->pvmList[i], pdd->ddHalInfo.vmiData.lDisplayPitch))
            WARN("Video memory heap %lu of the display driver is not usable\n", i);
    }

    ppdev->pDirectDraw = pdd;
}

VOID
DDRAW_vDetachDevice(
    _Inout_ PPDEVOBJ ppdev)
{
    PENGDIRECTDRAW pdd = ppdev->pDirectDraw;

    if (pdd == NULL)
        return;

    ASSERT(pdd->ppdev == ppdev);
    ASSERT(pdd->cUsers == 0);
    ASSERT(!pdd->bEnabled);
    ASSERT(IsListEmpty(&ppdev->DeviceBitmapList));
    ppdev->pDirectDraw = NULL;
    DDRAW_vDelete(pdd);
}

VOID
DDRAW_vExchangeDevices(
    _Inout_ PPDEVOBJ ppdev,
    _Inout_ PPDEVOBJ ppdev2)
{
    PENGDIRECTDRAW pdd = ppdev->pDirectDraw;

    ASSERT(ppdev != ppdev2);
    ppdev->pDirectDraw = ppdev2->pDirectDraw;
    ppdev2->pDirectDraw = pdd;
    if (ppdev->pDirectDraw != NULL)
    {
        ASSERT(ppdev->pDirectDraw->ppdev == ppdev2);
        ASSERT(ppdev->pDirectDraw->cUsers == 0);
        ppdev->pDirectDraw->ppdev = ppdev;
        ASSERT(ppdev->pDirectDraw->ddGlobal.dhpdev == ppdev->dhpdev);
    }
    if (ppdev2->pDirectDraw != NULL)
    {
        ASSERT(ppdev2->pDirectDraw->ppdev == ppdev);
        ASSERT(ppdev2->pDirectDraw->cUsers == 0);
        ppdev2->pDirectDraw->ppdev = ppdev2;
        ASSERT(ppdev2->pDirectDraw->ddGlobal.dhpdev == ppdev2->dhpdev);
    }
}

BOOLEAN
DDRAW_bQueryInfo(
    _Inout_ PENGDIRECTDRAW pdd,
    _In_ const GUID *pguid,
    _Out_writes_bytes_(cjData) PVOID pvData,
    _In_ DWORD cjData,
    _Out_opt_ PDWORD pcjActual)
{
    DD_GETDRIVERINFODATA Data;

    RtlZeroMemory(pvData, cjData);
    if (!(pdd->ddHalInfo.dwFlags & DDHALINFO_GETDRIVERINFOSET) || pdd->ddHalInfo.GetDriverInfo == NULL)
        return FALSE;

    RtlZeroMemory(&Data, sizeof(Data));
    Data.dhpdev = pdd->ddGlobal.dhpdev;
    Data.dwSize = sizeof(Data);
    Data.guidInfo = *pguid;
    Data.dwExpectedSize = cjData;
    Data.lpvData = pvData;
    Data.ddRVal = DDERR_CURRENTLYNOTAVAIL;
    if (pdd->ddHalInfo.GetDriverInfo(&Data) != DDHAL_DRIVER_HANDLED || Data.ddRVal != DD_OK)
    {
        RtlZeroMemory(pvData, cjData);
        return FALSE;
    }
    if (pcjActual != NULL)
        *pcjActual = min(Data.dwActualSize, cjData);
    return TRUE;
}

static
BOOLEAN
DDRAW_bEnable(
    _Inout_ PENGDIRECTDRAW pdd)
{
    PPDEVOBJ ppdev = pdd->ppdev;

    ASSERT(!pdd->bEnabled);
    if (ppdev->pfn.EnableDirectDraw == NULL)
        return FALSE;

    RtlZeroMemory(&pdd->ddCallbacks, sizeof(pdd->ddCallbacks));
    RtlZeroMemory(&pdd->ddSurfaceCallbacks, sizeof(pdd->ddSurfaceCallbacks));
    RtlZeroMemory(&pdd->ddPaletteCallbacks, sizeof(pdd->ddPaletteCallbacks));
    pdd->ddCallbacks.dwSize = sizeof(pdd->ddCallbacks);
    pdd->ddSurfaceCallbacks.dwSize = sizeof(pdd->ddSurfaceCallbacks);
    pdd->ddPaletteCallbacks.dwSize = sizeof(pdd->ddPaletteCallbacks);
    if (!ppdev->pfn.EnableDirectDraw(ppdev->dhpdev, &pdd->ddCallbacks, &pdd->ddSurfaceCallbacks,
                                     &pdd->ddPaletteCallbacks))
    {
        WARN("The display driver did not enable DirectDraw\n");
        return FALSE;
    }

    DDRAW_bQueryInfo(pdd, &GUID_MiscellaneousCallbacks, &pdd->ddMiscCallbacks, sizeof(pdd->ddMiscCallbacks), NULL);
    DDRAW_bQueryInfo(pdd, &GUID_NTCallbacks, &pdd->ddNtCallbacks, sizeof(pdd->ddNtCallbacks), NULL);
    pdd->bEnabled = TRUE;
    return TRUE;
}

BOOLEAN
DDRAW_bAddUser(
    _Inout_ PPDEVOBJ ppdev)
{
    PENGDIRECTDRAW pdd = ppdev->pDirectDraw;

    ASSERT(EngIsSemaphoreOwnedByCurrentThread(ppdev->hsemDevLock));
    if (pdd == NULL || (ppdev->flFlags & PDEV_DISABLED))
        return FALSE;

    ASSERT(pdd->bEnabled == (pdd->cUsers != 0));
    if (!pdd->bEnabled && !DDRAW_bEnable(pdd))
        return FALSE;
    pdd->cUsers++;
    SOLID_vForgetAll();
    return TRUE;
}

VOID
DDRAW_vRemoveUser(
    _Inout_ PPDEVOBJ ppdev)
{
    PENGDIRECTDRAW pdd = ppdev->pDirectDraw;

    ASSERT(EngIsSemaphoreOwnedByCurrentThread(ppdev->hsemDevLock));
    ASSERT(pdd != NULL);
    ASSERT(pdd->bEnabled);
    ASSERT(pdd->cUsers != 0);
    if (--pdd->cUsers != 0)
        return;

    ASSERT(pdd->pVisible == NULL);
    pdd->bEnabled = FALSE;
    if (ppdev->pfn.DisableDirectDraw != NULL)
        ppdev->pfn.DisableDirectDraw(ppdev->dhpdev);
}
