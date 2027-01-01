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

#define DDRAW_MAX_TEXTURE_FORMATS 256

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
        if (!VIDMEM_bInitializeHeap(&pdd->pvmList[i], pdd->ddHalInfo.vmiData.lDisplayPitch) &&
            !(pdd->pvmList[i].dwFlags & VIDMEM_ISNONLOCAL))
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
DDRAW_bAskDriver(
    _Inout_ PENGDIRECTDRAW pdd,
    _In_ const GUID *pguid,
    _Inout_updates_bytes_(cjData) PVOID pvData,
    _In_ DWORD cjData,
    _Out_opt_ PDWORD pcjActual)
{
    DD_GETDRIVERINFODATA Data;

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
        return FALSE;
    if (pcjActual != NULL)
        *pcjActual = min(Data.dwActualSize, cjData);
    return TRUE;
}

BOOLEAN
DDRAW_bQueryInfo(
    _Inout_ PENGDIRECTDRAW pdd,
    _In_ const GUID *pguid,
    _Out_writes_bytes_(cjData) PVOID pvData,
    _In_ DWORD cjData,
    _Out_opt_ PDWORD pcjActual)
{
    RtlZeroMemory(pvData, cjData);
    if (DDRAW_bAskDriver(pdd, pguid, pvData, cjData, pcjActual))
        return TRUE;
    RtlZeroMemory(pvData, cjData);
    return FALSE;
}

static
VOID
DDRAW_vDisableAgpHeaps(
    _Inout_ PENGDIRECTDRAW pdd)
{
    DWORD i;

    for (i = 0; i < pdd->cHeaps; i++)
    {
        if (pdd->pvmList[i].dwFlags & VIDMEM_ISNONLOCAL)
            VIDMEM_vDeleteHeap(&pdd->pvmList[i]);
    }
    pdd->cAgpHeaps = 0;
    if (pdd->AgpServices.Context != NULL)
        pdd->AgpServices.Dereference(pdd->AgpServices.Context);
    RtlZeroMemory(&pdd->AgpServices, sizeof(pdd->AgpServices));
}

static
VOID
DDRAW_vEnableAgpHeaps(
    _Inout_ PENGDIRECTDRAW pdd)
{
    DD_UPDATENONLOCALHEAPDATA Update;
    ULONGLONG cjLimit, cjHeap;
    PVIDEOMEMORY pvm;
    DWORD i, cjReturned = 0;

    ASSERT(pdd->cAgpHeaps == 0);
    ASSERT(pdd->AgpServices.Context == NULL);
    for (i = 0; i < pdd->cHeaps && !(pdd->pvmList[i].dwFlags & VIDMEM_ISNONLOCAL); i++)
        ;
    if (i == pdd->cHeaps)
        return;
    if (EngDeviceIoControl(pdd->ppdev->hSpooler, IOCTL_VIDEO_GET_WIN32K_AGP_SERVICES, NULL, 0, &pdd->AgpServices,
                           sizeof(pdd->AgpServices), &cjReturned) != ERROR_SUCCESS)
    {
        RtlZeroMemory(&pdd->AgpServices, sizeof(pdd->AgpServices));
        return;
    }
    ASSERT(cjReturned == sizeof(pdd->AgpServices));

    cjLimit = pdd->AgpServices.Agp.AllocationLimit;
    for (; i < pdd->cHeaps; i++)
    {
        pvm = &pdd->pvmList[i];
        if (!(pvm->dwFlags & VIDMEM_ISNONLOCAL))
            continue;
        if (!VIDMEM_bInitializeAgpHeap(pvm, &pdd->AgpServices, cjLimit))
        {
            WARN("AGP memory heap %lu of the display driver is not usable\n", i);
            continue;
        }

        RtlZeroMemory(&Update, sizeof(Update));
        Update.lpDD = &pdd->ddGlobal;
        Update.dwHeap = i;
        Update.fpGARTLin = pvm->lpHeap->fpGARTLin;
        Update.fpGARTDev = pvm->lpHeap->fpGARTDev;
        Update.ulPolicyMaxBytes = (ULONG_PTR)min(cjLimit, MAXULONG);
        Update.ddRVal = DD_OK;
        if (!DDRAW_bAskDriver(pdd, &GUID_UpdateNonLocalHeap, &Update, sizeof(Update), NULL) || Update.ddRVal != DD_OK)
        {
            WARN("The display driver refused its AGP memory heap %lu\n", i);
            VIDMEM_vDeleteHeap(pvm);
            continue;
        }
        cjHeap = pvm->lpHeap->dwTotalSize;
        ASSERT(cjHeap <= cjLimit);
        cjLimit -= cjHeap;
        pdd->cAgpHeaps++;
    }
    if (pdd->cAgpHeaps == 0)
        DDRAW_vDisableAgpHeaps(pdd);
}

static
HRESULT
WINAPI
DDRAW_hrParseUnknownCommand(
    _In_ LPVOID pvCommand,
    _Out_ LPVOID *ppvNext)
{
    const D3DNTHAL_DP2COMMAND *pCommand = pvCommand;
    ULONG cj;

    *ppvNext = pvCommand;
    switch (pCommand->bCommand)
    {
        case D3DNTDP2OP_VIEWPORTINFO:
            cj = sizeof(D3DNTHAL_DP2VIEWPORTINFO);
            break;
        case D3DNTDP2OP_WINFO:
            cj = sizeof(D3DNTHAL_DP2WINFO);
            break;
        default:
            return D3DNTERR_COMMAND_UNPARSED;
    }
    *ppvNext = (PBYTE)pvCommand + sizeof(*pCommand) + pCommand->wStateCount * cj;
    return DD_OK;
}

static
VOID
DDRAW_vEnable3d(
    _Inout_ PENGDIRECTDRAW pdd)
{
    const D3DNTHAL_CALLBACKS *pCallbacks = pdd->ddHalInfo.lpD3DHALCallbacks;
    const D3DNTHAL_GLOBALDRIVERDATA *pGlobal = pdd->ddHalInfo.lpD3DGlobalDriverData;

    pdd->b3d = FALSE;
    RtlZeroMemory(&pdd->ddMisc2Callbacks, sizeof(pdd->ddMisc2Callbacks));
    RtlZeroMemory(&pdd->ddBufferCallbacks, sizeof(pdd->ddBufferCallbacks));
    RtlZeroMemory(&pdd->d3dCallbacks, sizeof(pdd->d3dCallbacks));
    RtlZeroMemory(&pdd->d3dCallbacks3, sizeof(pdd->d3dCallbacks3));
    RtlZeroMemory(&pdd->d3dGlobal, sizeof(pdd->d3dGlobal));
    if (!(pdd->ddHalInfo.ddCaps.dwCaps & DDCAPS_3D) || pCallbacks == NULL || pGlobal == NULL ||
        pCallbacks->ContextCreate == NULL || pCallbacks->ContextDestroy == NULL)
    {
        return;
    }
    if (!DDRAW_bQueryInfo(pdd, &GUID_D3DCallbacks3, &pdd->d3dCallbacks3, sizeof(pdd->d3dCallbacks3), NULL) ||
        !DDRAW_HOOKED(pdd->d3dCallbacks3, D3DNTHAL3_CB32_DRAWPRIMITIVES2, DrawPrimitives2) ||
        !DDRAW_bQueryInfo(pdd, &GUID_Miscellaneous2Callbacks, &pdd->ddMisc2Callbacks, sizeof(pdd->ddMisc2Callbacks), NULL) ||
        !DDRAW_HOOKED(pdd->ddMisc2Callbacks, DDHAL_MISC2CB32_CREATESURFACEEX, CreateSurfaceEx))
    {
        WARN("The display driver has no DirectX 7 level 3D interface\n");
        return;
    }

    DDRAW_bAskDriver(pdd, &GUID_D3DParseUnknownCommandCallback, DDRAW_hrParseUnknownCommand, 0, NULL);
    pdd->d3dCallbacks = *pCallbacks;
    pdd->d3dGlobal = *pGlobal;
    if (pdd->d3dGlobal.lpTextureFormats == NULL)
        pdd->d3dGlobal.dwNumTextureFormats = 0;
    pdd->d3dGlobal.dwNumTextureFormats = min(pdd->d3dGlobal.dwNumTextureFormats, DDRAW_MAX_TEXTURE_FORMATS);
    if (pdd->ddHalInfo.lpD3DBufCallbacks != NULL)
        pdd->ddBufferCallbacks = *pdd->ddHalInfo.lpD3DBufCallbacks;
    pdd->b3d = TRUE;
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
    DDRAW_vEnable3d(pdd);
    DDRAW_vEnableAgpHeaps(pdd);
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
    DDRAW_vDisableAgpHeaps(pdd);
}
