/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Driver-managed compatible bitmaps (DrvCreateDeviceBitmap)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "devbmp.h"

DBG_DEFAULT_CHANNEL(EngSurface);

BOOLEAN
DEVBMP_bIsDriverBitmap(
    _In_ PSURFACE psurf)
{
    ASSERT(psurf != NULL);
    return EngpSurfaceIsDriverBitmap((psurf->flags & DRIVER_CREATED_SURFACE) != 0,
                                     (psurf->flags & REDIRECTION_SURFACE) != 0,
                                     psurf->SurfObj.dhsurf != NULL) &&
           psurf->SurfObj.hdev != NULL;
}

static
VOID
DEVBMP_vDeleteRejected(
    _In_ PPDEVOBJ ppdev,
    _In_ HBITMAP hbm)
{
    PSURFACE psurf;

    psurf = SURFACE_ShareLockSurface(hbm);
    if (psurf == NULL)
        return;

    if (psurf->SurfObj.dhsurf != NULL)
    {
        ppdev->pfn.DeleteDeviceBitmap(psurf->SurfObj.dhsurf);
        psurf->SurfObj.dhsurf = NULL;
    }
    ASSERT(psurf->leDeviceBitmap.Flink == NULL);
    SURFACE_ShareUnlockSurface(psurf);
    GreDeleteObject(hbm);
}

HBITMAP
DEVBMP_hbmCreateCompatible(
    _In_ PPDEVOBJ ppdev,
    _In_ LONG cx,
    _In_ LONG cy,
    _In_ ULONG iFormat,
    _Out_ PBOOLEAN pbFailed)
{
    PSURFACE psurf;
    HBITMAP hbm;
    SIZEL sizl;
    FLONG flHooks;

    ASSERT(ppdev != NULL);
    ASSERT(pbFailed != NULL);
    ASSERT(cx > 0);
    ASSERT(cy > 0);

    *pbFailed = FALSE;

    if (!EngpWantsDeviceBitmap((ppdev->flFlags & PDEV_DISPLAY) != 0 && !(ppdev->flFlags & PDEV_UMPD),
                               ppdev->pfn.CreateDeviceBitmap != NULL,
                               ppdev->dwAccelerationLevel,
                               iFormat,
                               ppdev->devinfo.iDitherFormat))
    {
        return NULL;
    }

    sizl.cx = cx;
    sizl.cy = cy;

    EngAcquireSemaphore(ppdev->hsemDevLock);

    if ((ppdev->flFlags & PDEV_DISABLED) || ppdev->pfn.CreateDeviceBitmap == NULL)
    {
        EngReleaseSemaphore(ppdev->hsemDevLock);
        return NULL;
    }

    ASSERT(ppdev->pfn.DeleteDeviceBitmap != NULL);
    hbm = ppdev->pfn.CreateDeviceBitmap(ppdev->dhpdev, sizl, iFormat);

    switch (EngpClassifyDeviceBitmap(hbm))
    {
        case EngpDevBitmapGdiManaged:
            EngReleaseSemaphore(ppdev->hsemDevLock);
            return NULL;

        case EngpDevBitmapFailed:
            EngReleaseSemaphore(ppdev->hsemDevLock);
            *pbFailed = TRUE;
            return NULL;

        case EngpDevBitmapDriverManaged:
            break;
    }

    psurf = SURFACE_ShareLockSurface(hbm);
    if (psurf == NULL ||
        !EngpDeviceBitmapMatches(psurf->SurfObj.hdev == (HDEV)ppdev,
                                 psurf->SurfObj.sizlBitmap.cx,
                                 psurf->SurfObj.sizlBitmap.cy,
                                 psurf->SurfObj.iBitmapFormat,
                                 cx,
                                 cy,
                                 iFormat) ||
        !DEVBMP_bIsDriverBitmap(psurf))
    {
        ERR("DrvCreateDeviceBitmap returned an unusable surface %p (%ldx%ld, format %lu)\n", hbm, cx, cy, iFormat);
        if (psurf != NULL)
            SURFACE_ShareUnlockSurface(psurf);
        DEVBMP_vDeleteRejected(ppdev, hbm);
        EngReleaseSemaphore(ppdev->hsemDevLock);
        return NULL;
    }

    ASSERT(psurf->leDeviceBitmap.Flink == NULL);
    ASSERT(psurf->SurfObj.dhpdev == ppdev->dhpdev);

    flHooks = EngpFilterHooksForAccelLevel(ppdev->dwAccelerationLevel, psurf->flags & HOOK_FLAGS);
    psurf->flags = (psurf->flags & ~HOOK_FLAGS) | flHooks | API_BITMAP | DDB_SURFACE;
    psurf->hdc = NULL;

    PDEVOBJ_vReference(ppdev);
    InsertTailList(&ppdev->DeviceBitmapList, &psurf->leDeviceBitmap);
    GDIOBJ_vSetObjectOwner(&psurf->BaseObject, GDI_OBJ_HMGR_POWNED);

    SURFACE_ShareUnlockSurface(psurf);
    EngReleaseSemaphore(ppdev->hsemDevLock);
    return hbm;
}

BOOLEAN
DEVBMP_bDelete(
    _Inout_ PSURFACE psurf)
{
    PPDEVOBJ ppdev;
    DHSURF dhsurf;

    if (psurf->leDeviceBitmap.Flink == NULL)
        return FALSE;

    ppdev = (PPDEVOBJ)psurf->SurfObj.hdev;
    ASSERT(ppdev != NULL);

    EngAcquireSemaphore(ppdev->hsemDevLock);

    if (psurf->leDeviceBitmap.Flink == NULL)
    {
        ASSERT(!DEVBMP_bIsDriverBitmap(psurf));
        EngReleaseSemaphore(ppdev->hsemDevLock);
        return FALSE;
    }

    ASSERT(DEVBMP_bIsDriverBitmap(psurf));
    ASSERT(!IsListEmpty(&ppdev->DeviceBitmapList));
    RemoveEntryList(&psurf->leDeviceBitmap);
    psurf->leDeviceBitmap.Flink = NULL;
    psurf->leDeviceBitmap.Blink = NULL;

    dhsurf = psurf->SurfObj.dhsurf;
    ASSERT(dhsurf != NULL);
    ASSERT(psurf->flags & DRIVER_CREATED_SURFACE);
    ppdev->pfn.DeleteDeviceBitmap(dhsurf);
    psurf->SurfObj.dhsurf = NULL;

    EngReleaseSemaphore(ppdev->hsemDevLock);
    PDEVOBJ_vRelease(ppdev);
    return TRUE;
}

static
BOOLEAN
DEVBMP_bCopy(
    _In_ PPDEVOBJ ppdev,
    _Inout_ SURFOBJ *psoDest,
    _In_ SURFOBJ *psoSrc)
{
    PSURFACE psurfDest = CONTAINING_RECORD(psoDest, SURFACE, SurfObj);
    PSURFACE psurfSrc = CONTAINING_RECORD(psoSrc, SURFACE, SurfObj);
    RECTL rcl;
    POINTL ptl = {0, 0};

    ASSERT(EngIsSemaphoreOwnedByCurrentThread(ppdev->hsemDevLock));
    ASSERT(psoDest->sizlBitmap.cx == psoSrc->sizlBitmap.cx);
    ASSERT(psoDest->sizlBitmap.cy == psoSrc->sizlBitmap.cy);
    ASSERT(psoDest->iBitmapFormat == psoSrc->iBitmapFormat);

    rcl.left = 0;
    rcl.top = 0;
    rcl.right = psoDest->sizlBitmap.cx;
    rcl.bottom = psoDest->sizlBitmap.cy;

    if ((psurfDest->flags | psurfSrc->flags) & HOOK_COPYBITS)
        return ppdev->pfn.CopyBits(psoDest, psoSrc, NULL, NULL, &rcl, &ptl);

    return EngCopyBits(psoDest, psoSrc, NULL, NULL, &rcl, &ptl);
}

static
BOOLEAN
DEVBMP_bConvertToDib(
    _In_ PPDEVOBJ ppdev,
    _Inout_ PSURFACE psurf)
{
    SURFOBJ *pso = &psurf->SurfObj;
    PSURFACE psurfTmp;
    PVOID pvSection, pvBits;
    ULONG lDelta, cjBits;
    BOOLEAN bCopied;

    ASSERT(EngIsSemaphoreOwnedByCurrentThread(ppdev->hsemDevLock));
    ASSERT(pso->hdev == (HDEV)ppdev);
    ASSERT(DEVBMP_bIsDriverBitmap(psurf));
    ASSERT(pso->iBitmapFormat <= BMF_32BPP);

    lDelta = WIDTH_BYTES_ALIGN32(pso->sizlBitmap.cx, gajBitsPerFormat[pso->iBitmapFormat]);
    if (!NT_SUCCESS(RtlULongMult(lDelta, pso->sizlBitmap.cy, &cjBits)))
        return FALSE;

    pvBits = EngAllocSectionMem(&pvSection, FL_ZERO_MEMORY, cjBits, TAG_DIB);
    if (pvBits == NULL)
        return FALSE;
    EngFreeSectionMem(pvSection, NULL);

    psurfTmp = SURFACE_AllocSurface(STYPE_BITMAP,
                                    pso->sizlBitmap.cx,
                                    pso->sizlBitmap.cy,
                                    pso->iBitmapFormat,
                                    BMF_TOPDOWN,
                                    lDelta,
                                    cjBits,
                                    pvBits);
    if (psurfTmp == NULL)
    {
        EngFreeSectionMem(NULL, pvBits);
        return FALSE;
    }

    bCopied = DEVBMP_bCopy(ppdev, &psurfTmp->SurfObj, pso);
    if (!bCopied)
        ERR("Could not read device bitmap %p back; its contents are lost\n", pso->hsurf);

    psurfTmp->SurfObj.pvBits = NULL;
    psurfTmp->SurfObj.pvScan0 = NULL;
    GDIOBJ_vDeleteObject(&psurfTmp->BaseObject);

    ASSERT(psurf->leDeviceBitmap.Flink != NULL);
    RemoveEntryList(&psurf->leDeviceBitmap);
    psurf->leDeviceBitmap.Flink = NULL;
    psurf->leDeviceBitmap.Blink = NULL;

    ppdev->pfn.DeleteDeviceBitmap(pso->dhsurf);

    pso->dhsurf = NULL;
    pso->dhpdev = NULL;
    pso->iType = STYPE_BITMAP;
    pso->pvBits = pvBits;
    pso->pvScan0 = pvBits;
    pso->lDelta = lDelta;
    pso->cjBits = cjBits;
    pso->fjBitmap = BMF_TOPDOWN | BMF_KMSECTION;
    psurf->flags &= ~(HOOK_FLAGS | DRIVER_CREATED_SURFACE);

    ASSERT(!DEVBMP_bIsDriverBitmap(psurf));
    return TRUE;
}

ULONG
DEVBMP_cConvertAllToDib(
    _Inout_ PPDEVOBJ ppdev)
{
    PLIST_ENTRY pleNext;
    PSURFACE psurf;
    ULONG cConverted = 0, cFailed = 0;

    ASSERT(EngIsSemaphoreOwnedByCurrentThread(ppdev->hsemDevLock));

    pleNext = ppdev->DeviceBitmapList.Flink;
    while (pleNext != &ppdev->DeviceBitmapList)
    {
        psurf = CONTAINING_RECORD(pleNext, SURFACE, leDeviceBitmap);
        pleNext = pleNext->Flink;

        if (DEVBMP_bConvertToDib(ppdev, psurf))
        {
            cConverted++;
        }
        else
        {
            ERR("Could not convert device bitmap %p to a DIB\n", psurf->SurfObj.hsurf);
            cFailed++;
        }
    }

    ASSERT(cFailed != 0 || IsListEmpty(&ppdev->DeviceBitmapList));

    while (cConverted-- != 0)
        PDEVOBJ_vRelease(ppdev);

    return cFailed;
}

struct _PDEVOBJ *
DEVBMP_ppdevLockBitmap(
    _In_ PSURFACE psurf)
{
    PPDEVOBJ ppdev;

    if (!DEVBMP_bIsDriverBitmap(psurf))
        return NULL;

    ppdev = (PPDEVOBJ)psurf->SurfObj.hdev;
    EngAcquireSemaphore(ppdev->hsemDevLock);
    if (!DEVBMP_bIsDriverBitmap(psurf))
    {
        EngReleaseSemaphore(ppdev->hsemDevLock);
        return NULL;
    }

    ASSERT(psurf->leDeviceBitmap.Flink != NULL);
    return ppdev;
}

VOID
DEVBMP_vUnlockBitmap(
    _In_opt_ PPDEVOBJ ppdev)
{
    if (ppdev != NULL)
        EngReleaseSemaphore(ppdev->hsemDevLock);
}

PSURFACE
DEVBMP_psurfAcquireBits(
    _In_ PSURFACE psurf,
    _In_ BOOLEAN bRead,
    _Out_ PPDEVOBJ *pppdevLocked)
{
    PPDEVOBJ ppdev;
    PSURFACE psurfBits;

    ASSERT(pppdevLocked != NULL);

    ppdev = DEVBMP_ppdevLockBitmap(psurf);
    *pppdevLocked = ppdev;
    if (ppdev == NULL)
        return psurf;

    if (psurf->SurfObj.iType == STYPE_BITMAP && !(psurf->flags & HOOK_FLAGS))
    {
        ASSERT(psurf->SurfObj.pvScan0 != NULL);
        return psurf;
    }

    psurfBits = SURFACE_AllocSurface(STYPE_BITMAP,
                                     psurf->SurfObj.sizlBitmap.cx,
                                     psurf->SurfObj.sizlBitmap.cy,
                                     psurf->SurfObj.iBitmapFormat,
                                     BMF_TOPDOWN,
                                     0,
                                     0,
                                     NULL);
    if (psurfBits == NULL)
    {
        DEVBMP_vUnlockBitmap(ppdev);
        *pppdevLocked = NULL;
        return NULL;
    }

    if (bRead && !DEVBMP_bCopy(ppdev, &psurfBits->SurfObj, &psurf->SurfObj))
    {
        GDIOBJ_vDeleteObject(&psurfBits->BaseObject);
        DEVBMP_vUnlockBitmap(ppdev);
        *pppdevLocked = NULL;
        return NULL;
    }

    return psurfBits;
}

BOOLEAN
DEVBMP_bReleaseBits(
    _In_ PSURFACE psurf,
    _In_ PSURFACE psurfBits,
    _In_ BOOLEAN bWrite,
    _In_opt_ PPDEVOBJ ppdevLocked)
{
    BOOLEAN bResult = TRUE;

    if (psurfBits != psurf)
    {
        ASSERT(ppdevLocked != NULL);
        ASSERT(DEVBMP_bIsDriverBitmap(psurf));
        if (bWrite)
            bResult = DEVBMP_bCopy(ppdevLocked, &psurf->SurfObj, &psurfBits->SurfObj);
        GDIOBJ_vDeleteObject(&psurfBits->BaseObject);
    }

    DEVBMP_vUnlockBitmap(ppdevLocked);
    return bResult;
}
