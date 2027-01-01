/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DirectDraw objects and system services on XDDM display drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "../eng/devbmp.h"
#include "ddrawobj.h"

DBG_DEFAULT_CHANNEL(EngDev);

#define DDHANDLE_INDEX_BITS  16
#define DDHANDLE_INDEX_MASK  ((1u << DDHANDLE_INDEX_BITS) - 1)
#define DDHANDLE_GROWTH      64
#define DDSURF_MAX_DIMENSION 32767
#define DDSURF_FREE_RETRIES  4096
#define DDFLIP_RESTORE_TRIES 200

#define DDSURF_UNSUPPORTED_CAPS (DDSCAPS_VIDEOPORT | DDSCAPS_EXECUTEBUFFER)

#define DDSURF_VIDEO_CAPS (DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM | DDSCAPS_NONLOCALVIDMEM | DDSCAPS_PRIMARYSURFACE | \
                           DDSCAPS_FRONTBUFFER | DDSCAPS_BACKBUFFER | DDSCAPS_FLIP | DDSCAPS_OVERLAY)

#define DDSURF_FORMAT_A16B16G16R16  36
#define DDSURF_FORMAT_Q16W16V16U16  110
#define DDSURF_FORMAT_R16F          111
#define DDSURF_FORMAT_G16R16F       112
#define DDSURF_FORMAT_A16B16G16R16F 113
#define DDSURF_FORMAT_R32F          114
#define DDSURF_FORMAT_G32R32F       115
#define DDSURF_FORMAT_A32B32G32R32F 116

#define DDBLT_ALLOWED (DDBLT_ASYNC | DDBLT_COLORFILL | DDBLT_DDFX | DDBLT_KEYDEST | DDBLT_KEYDESTOVERRIDE | \
                       DDBLT_KEYSRC | DDBLT_KEYSRCOVERRIDE | DDBLT_ROP | DDBLT_WAIT | DDBLT_DEPTHFILL | \
                       DDBLT_DONOTWAIT | DDBLT_PRESENTATION | DDBLT_LAST_PRESENTATION)

typedef struct _DDHANDLEENTRY
{
    PDDOBJECT pObject;
    USHORT usUnique;
} DDHANDLEENTRY, *PDDHANDLEENTRY;

static EX_PUSH_LOCK gDdLock;
static PDDHANDLEENTRY gpDdHandles;
static ULONG gcDdHandles;
static ULONG giDdFirstFree;
static LIST_ENTRY gDdLocals = { &gDdLocals, &gDdLocals };

VOID
DDRAW_vLockTable(VOID)
{
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&gDdLock);
}

VOID
DDRAW_vUnlockTable(VOID)
{
    ExReleasePushLockExclusive(&gDdLock);
    KeLeaveCriticalRegion();
}

BOOLEAN
DDRAW_bInsertHandle(
    _Inout_ PDDOBJECT pObject)
{
    PDDHANDLEENTRY pNew;
    ULONG i, cNew;

    for (i = max(giDdFirstFree, 1); i < gcDdHandles && gpDdHandles[i].pObject != NULL; i++)
        ;
    if (i >= gcDdHandles)
    {
        cNew = gcDdHandles + max(gcDdHandles, DDHANDLE_GROWTH);
        cNew = min(cNew, DDHANDLE_INDEX_MASK + 1);
        if (cNew == gcDdHandles)
            return FALSE;
        pNew = ExAllocatePoolZero(PagedPool, cNew * sizeof(*pNew), GDITAG_DDRAW);
        if (pNew == NULL)
            return FALSE;
        if (gpDdHandles != NULL)
        {
            RtlCopyMemory(pNew, gpDdHandles, gcDdHandles * sizeof(*pNew));
            ExFreePoolWithTag(gpDdHandles, GDITAG_DDRAW);
        }
        i = max(gcDdHandles, 1);
        gpDdHandles = pNew;
        gcDdHandles = cNew;
    }

    ASSERT(gpDdHandles[i].pObject == NULL);
    giDdFirstFree = i + 1;
    if (++gpDdHandles[i].usUnique == 0)
        gpDdHandles[i].usUnique = 1;
    gpDdHandles[i].pObject = pObject;
    pObject->hObject = UlongToHandle(((ULONG)gpDdHandles[i].usUnique << DDHANDLE_INDEX_BITS) | i);
    return TRUE;
}

static
PDDOBJECT
DDRAW_pLookup(
    _In_opt_ HANDLE hObject,
    _In_ DDOBJTYPE Type)
{
    ULONG ulHandle = HandleToUlong(hObject), i = ulHandle & DDHANDLE_INDEX_MASK;
    PDDOBJECT pObject;

    if (i == 0 || i >= gcDdHandles)
        return NULL;
    pObject = gpDdHandles[i].pObject;
    if (pObject == NULL || pObject->hObject != UlongToHandle(ulHandle) || pObject->Type != Type ||
        pObject->pLocal->Process != PsGetCurrentProcess())
    {
        return NULL;
    }
    return pObject;
}

static
VOID
DDRAW_vFreeHandle(
    _In_ ULONG i,
    _In_ PDDOBJECT pObject)
{
    ASSERT(i != 0);
    ASSERT(i < gcDdHandles);
    ASSERT(gpDdHandles[i].pObject == pObject);
    gpDdHandles[i].pObject = NULL;
    giDdFirstFree = min(giDdFirstFree, i);
}

VOID
DDRAW_vRemoveHandle(
    _Inout_ PDDOBJECT pObject)
{
    ULONG i = HandleToUlong(pObject->hObject) & DDHANDLE_INDEX_MASK;

    DDRAW_vLockTable();
    DDRAW_vFreeHandle(i, pObject);
    DDRAW_vUnlockTable();
}

/* Objects only go away under the device lock of their PDEV, so a pointer returned here is valid until the unlock */
PVOID
DDRAW_pvLock(
    _In_opt_ HANDLE hObject,
    _In_ DDOBJTYPE Type,
    _Out_ PPDEVOBJ *pppdev)
{
    PDDOBJECT pObject;
    PPDEVOBJ ppdev;

    *pppdev = NULL;
    DDRAW_vLockTable();
    pObject = DDRAW_pLookup(hObject, Type);
    if (pObject == NULL)
    {
        DDRAW_vUnlockTable();
        return NULL;
    }
    ppdev = pObject->pLocal->ppdev;
    PDEVOBJ_vReference(ppdev);
    DDRAW_vUnlockTable();

    EngAcquireSemaphore(ppdev->hsemDevLock);
    DDRAW_vLockTable();
    pObject = DDRAW_pLookup(hObject, Type);
    if (pObject != NULL && pObject->pLocal->ppdev != ppdev)
        pObject = NULL;
    DDRAW_vUnlockTable();
    if (pObject == NULL)
    {
        EngReleaseSemaphore(ppdev->hsemDevLock);
        PDEVOBJ_vRelease(ppdev);
        return NULL;
    }
    *pppdev = ppdev;
    return pObject;
}

VOID
DDRAW_vUnlock(
    _In_ PPDEVOBJ ppdev)
{
    EngReleaseSemaphore(ppdev->hsemDevLock);
    PDEVOBJ_vRelease(ppdev);
}

PDDSURFOBJ
DDSURF_pSibling(
    _In_opt_ HANDLE hSurface,
    _In_ PDDLOCALOBJ pLocal)
{
    PDDOBJECT pObject;

    DDRAW_vLockTable();
    pObject = DDRAW_pLookup(hSurface, DdSurface);
    if (pObject != NULL && pObject->pLocal != pLocal)
        pObject = NULL;
    DDRAW_vUnlockTable();
    return (PDDSURFOBJ)pObject;
}

BOOLEAN
DDRAW_bCapture(
    _Out_writes_bytes_(cj) PVOID pvData,
    _In_opt_ const VOID *pvUser,
    _In_ SIZE_T cj)
{
    BOOLEAN bSuccess = FALSE;

    _SEH2_TRY
    {
        ProbeForRead(pvUser, cj, sizeof(ULONG));
        RtlCopyMemory(pvData, pvUser, cj);
        bSuccess = TRUE;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        RtlZeroMemory(pvData, cj);
    }
    _SEH2_END;
    return bSuccess;
}

BOOLEAN
DDRAW_bReturn(
    _Out_writes_bytes_(cj) PVOID pvUser,
    _In_ const VOID *pvData,
    _In_ SIZE_T cj)
{
    BOOLEAN bSuccess = FALSE;

    _SEH2_TRY
    {
        ProbeForWrite(pvUser, cj, sizeof(ULONG));
        RtlCopyMemory(pvUser, pvData, cj);
        bSuccess = TRUE;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
    }
    _SEH2_END;
    return bSuccess;
}

static
VOID
DDSURF_vDetachOne(
    _Inout_ PDD_ATTACHLIST *ppList,
    _In_ PDD_SURFACE_LOCAL pAttached)
{
    PDD_ATTACHLIST pEntry;

    while ((pEntry = *ppList) != NULL)
    {
        if (pEntry->lpAttached == pAttached)
        {
            *ppList = pEntry->lpLink;
            ExFreePoolWithTag(pEntry, GDITAG_DDRAW);
            return;
        }
        ppList = &pEntry->lpLink;
    }
}

static
BOOLEAN
DDSURF_bAttached(
    _In_ PDDSURFOBJ pFrom,
    _In_ PDDSURFOBJ pTo)
{
    PDD_ATTACHLIST pEntry;

    for (pEntry = pFrom->ddLocal.lpAttachList; pEntry != NULL; pEntry = pEntry->lpLink)
    {
        if (pEntry->lpAttached == &pTo->ddLocal)
            return TRUE;
    }
    return FALSE;
}

static
BOOLEAN
DDSURF_bAttach(
    _Inout_ PDDSURFOBJ pFrom,
    _Inout_ PDDSURFOBJ pTo)
{
    PDD_ATTACHLIST pList, pListFrom;

    if (DDSURF_bAttached(pFrom, pTo))
        return TRUE;

    pList = ExAllocatePoolZero(PagedPool, sizeof(*pList), GDITAG_DDRAW);
    pListFrom = ExAllocatePoolZero(PagedPool, sizeof(*pListFrom), GDITAG_DDRAW);
    if (pList == NULL || pListFrom == NULL)
    {
        if (pList != NULL)
            ExFreePoolWithTag(pList, GDITAG_DDRAW);
        if (pListFrom != NULL)
            ExFreePoolWithTag(pListFrom, GDITAG_DDRAW);
        return FALSE;
    }
    pList->lpAttached = &pTo->ddLocal;
    pList->lpLink = pFrom->ddLocal.lpAttachList;
    pFrom->ddLocal.lpAttachList = pList;
    pListFrom->lpAttached = &pFrom->ddLocal;
    pListFrom->lpLink = pTo->ddLocal.lpAttachListFrom;
    pTo->ddLocal.lpAttachListFrom = pListFrom;
    return TRUE;
}

static
VOID
DDSURF_vDetach(
    _Inout_ PDDSURFOBJ pFrom,
    _Inout_ PDDSURFOBJ pTo)
{
    DDSURF_vDetachOne(&pFrom->ddLocal.lpAttachList, &pTo->ddLocal);
    DDSURF_vDetachOne(&pTo->ddLocal.lpAttachListFrom, &pFrom->ddLocal);
}

static
VOID
DDSURF_vDetachAll(
    _Inout_ PDDSURFOBJ pSurf)
{
    while (pSurf->ddLocal.lpAttachList != NULL)
        DDSURF_vDetach(pSurf, CONTAINING_RECORD(pSurf->ddLocal.lpAttachList->lpAttached, DDSURFOBJ, ddLocal));
    while (pSurf->ddLocal.lpAttachListFrom != NULL)
        DDSURF_vDetach(CONTAINING_RECORD(pSurf->ddLocal.lpAttachListFrom->lpAttached, DDSURFOBJ, ddLocal), pSurf);
}

BOOLEAN
DDSURF_bUsable(
    _In_ PDDSURFOBJ pSurf)
{
    return !pSurf->bLost && pSurf->Memory != DdMemoryNone;
}

BOOLEAN
DDSURF_bSystem(
    _In_ PDDSURFOBJ pSurf)
{
    return (pSurf->ddLocal.ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY) != 0;
}

BOOLEAN
DDSURF_bBuffer(
    _In_ PDDSURFOBJ pSurf)
{
    return (pSurf->ddLocal.ddsCaps.dwCaps & DDSCAPS_EXECUTEBUFFER) != 0;
}

BOOLEAN
DDSURF_bDrawable(
    _In_ PDDSURFOBJ pSurf)
{
    return DDSURF_bUsable(pSurf) && !DDSURF_bSystem(pSurf) && !DDSURF_bBuffer(pSurf);
}

static
BOOLEAN
DDSURF_bSource(
    _In_ PENGDIRECTDRAW pdd,
    _In_ PDDSURFOBJ pSurf)
{
    return DDSURF_bDrawable(pSurf) || (DDSURF_bUsable(pSurf) && !DDSURF_bBuffer(pSurf) &&
                                       (pdd->ddHalInfo.ddCaps.dwCaps & DDCAPS_CANBLTSYSMEM));
}

static
BOOLEAN
DDSURF_bOnScreen(
    _In_ PENGDIRECTDRAW pdd,
    _In_ PDDSURFOBJ pSurf)
{
    return pdd->pVisible != NULL ? pdd->pVisible == pSurf : pSurf->Memory == DdMemoryPrimary;
}

static
VOID
DDRAW_vUserMemoryFree(
    _In_ PVOID pv)
{
    SIZE_T cj = 0;

    ZwFreeVirtualMemory(NtCurrentProcess(), &pv, &cj, MEM_RELEASE);
}

static
PVOID
DDRAW_pvUserMemoryAlloc(
    _In_ SIZE_T cj)
{
    PVOID pv = NULL;

    if (cj == 0 || !NT_SUCCESS(ZwAllocateVirtualMemory(NtCurrentProcess(), &pv, EngUserZeroBits(), &cj,
                                                      MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)))
    {
        return NULL;
    }
    return pv;
}

VOID
DDSURF_vFreeUserMemory(
    _Inout_ PDDSURFOBJ pSurf)
{
    PDDUSERMEMORY pUser = pSurf->pUser;

    pSurf->pUser = NULL;
    if (pUser == NULL)
        return;
    ASSERT(pUser->cReferences != 0);
    if (--pUser->cReferences != 0)
        return;
    EngUnsecureMem(pUser->hSecure);
    DDRAW_vUserMemoryFree(pUser->pv);
    ExFreePoolWithTag(pUser, GDITAG_DDRAW);
}

PDDUSERMEMORY
DDRAW_pAllocateUserMemory(
    _In_ ULONG cj,
    _In_ ULONG cReferences)
{
    PDDUSERMEMORY pUser = ExAllocatePoolZero(PagedPool, sizeof(*pUser), GDITAG_DDRAW);

    if (pUser == NULL)
        return NULL;
    pUser->cReferences = cReferences;
    pUser->pv = DDRAW_pvUserMemoryAlloc(cj);
    if (pUser->pv != NULL)
    {
        pUser->hSecure = EngSecureMem(pUser->pv, cj);
        if (pUser->hSecure != NULL)
            return pUser;
        DDRAW_vUserMemoryFree(pUser->pv);
    }
    ExFreePoolWithTag(pUser, GDITAG_DDRAW);
    return NULL;
}

static
VOID
DDSURF_vIncludePointer(
    _Inout_ PPDEVOBJ ppdev,
    _Inout_ PDDSURFOBJ pSurf,
    _In_ BOOL bWrote)
{
    if (!pSurf->bPointerExcluded)
        return;

    pSurf->bPointerExcluded = FALSE;
    if (ppdev->Pointer.Exclude.right != -1)
    {
        MouseSafetyOnDrawEnd(ppdev, bWrote);
        return;
    }
    ASSERT(ppdev->SafetyRemoveCount != 0);
    if (--ppdev->SafetyRemoveCount < ppdev->SafetyRemoveLevel)
        ppdev->SafetyRemoveLevel = 0;
}

static
VOID
DDSURF_vExcludePointer(
    _Inout_ PPDEVOBJ ppdev,
    _Inout_ PDDSURFOBJ pSurf,
    _In_ const RECTL *prcl)
{
    if (pSurf->bPointerExcluded || !(ppdev->flFlags & PDEV_SOFTWARE_POINTER) || ppdev->Pointer.Exclude.right == -1)
        return;

    MouseSafetyOnDrawStart(ppdev, prcl->left, prcl->top, prcl->right, prcl->bottom);
    pSurf->bPointerExcluded = TRUE;
}

static
VOID
DDSURF_vUnlockDriver(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pSurf,
    _Out_ HRESULT *phr)
{
    PDD_SURFCB_UNLOCK pfnUnlock = NULL;
    DD_UNLOCKDATA Data;

    *phr = DD_OK;
    if (DDSURF_bSystem(pSurf))
        return;
    if (!DDSURF_bBuffer(pSurf) && DDRAW_HOOKED(pdd->ddSurfaceCallbacks, DDHAL_SURFCB32_UNLOCK, Unlock))
        pfnUnlock = pdd->ddSurfaceCallbacks.Unlock;
    if (DDSURF_bBuffer(pSurf) && DDRAW_HOOKED(pdd->ddBufferCallbacks, DDHAL_EXEBUFCB32_UNLOCKEXEBUF, UnlockD3DBuffer))
        pfnUnlock = pdd->ddBufferCallbacks.UnlockD3DBuffer;
    if (pfnUnlock == NULL)
        return;
    RtlZeroMemory(&Data, sizeof(Data));
    Data.lpDD = &pdd->ddGlobal;
    Data.lpDDSurface = &pSurf->ddLocal;
    if (pfnUnlock(&Data) == DDHAL_DRIVER_HANDLED)
        *phr = Data.ddRVal;
}

static
DWORD
DDSURF_dwFlip(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pCurrent,
    _Inout_ PDDSURFOBJ pTarget,
    _In_ DWORD dwFlags,
    _Out_ HRESULT *phr)
{
    BOOLEAN bOnScreen = pCurrent->Memory == DdMemoryPrimary || pdd->pVisible == pCurrent;
    DD_FLIPDATA Data;
    DWORD dwResult;

    *phr = DDERR_UNSUPPORTED;
    if (!DDRAW_HOOKED(pdd->ddSurfaceCallbacks, DDHAL_SURFCB32_FLIP, Flip))
        return DDHAL_DRIVER_NOTHANDLED;

    RtlZeroMemory(&Data, sizeof(Data));
    Data.lpDD = &pdd->ddGlobal;
    Data.lpSurfCurr = &pCurrent->ddLocal;
    Data.lpSurfTarg = &pTarget->ddLocal;
    Data.dwFlags = dwFlags;
    dwResult = pdd->ddSurfaceCallbacks.Flip(&Data);
    *phr = Data.ddRVal;
    if (dwResult == DDHAL_DRIVER_HANDLED && Data.ddRVal == DD_OK && bOnScreen)
        pdd->pVisible = pTarget->Memory == DdMemoryPrimary ? NULL : pTarget;
    return dwResult;
}

static
VOID
DDRAW_vShowGdiSurface(
    _Inout_ PENGDIRECTDRAW pdd)
{
    PDDSURFOBJ pVisible = pdd->pVisible, pSurf, pPrimary = NULL;
    PDDLOCALOBJ pLocal;
    DD_FLIPTOGDISURFACEDATA Data;
    LARGE_INTEGER liDelay;
    PLIST_ENTRY ple;
    HRESULT hr;
    ULONG i;

    if (pVisible == NULL)
        return;

    pLocal = pVisible->Object.pLocal;
    for (ple = pLocal->Surfaces.Flink; ple != &pLocal->Surfaces && pPrimary == NULL; ple = ple->Flink)
    {
        pSurf = CONTAINING_RECORD(ple, DDSURFOBJ, Link);
        if (pSurf->Memory == DdMemoryPrimary && !pSurf->bLost)
            pPrimary = pSurf;
    }

    ASSERT(pPrimary != NULL);
    liDelay.QuadPart = -10000;
    for (i = 0; pPrimary != NULL && pdd->pVisible != NULL && i < DDFLIP_RESTORE_TRIES; i++)
    {
        if (DDSURF_dwFlip(pdd, pVisible, pPrimary, 0, &hr) != DDHAL_DRIVER_HANDLED || hr != DDERR_WASSTILLDRAWING)
            break;
        /* The driver completes a pending flip at the next vertical blank */
        KeDelayExecutionThread(KernelMode, FALSE, &liDelay);
    }
    if (pdd->pVisible != NULL)
        ERR("The display driver did not return to the desktop surface\n");
    pdd->pVisible = NULL;

    if (DDRAW_HOOKED(pdd->ddNtCallbacks, DDHAL_NTCB32_FLIPTOGDISURFACE, FlipToGDISurface))
    {
        RtlZeroMemory(&Data, sizeof(Data));
        Data.lpDD = &pdd->ddGlobal;
        Data.dwToGDI = TRUE;
        pdd->ddNtCallbacks.FlipToGDISurface(&Data);
    }
}

static
BOOLEAN
DDSURF_bDestroyDriver(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pSurf)
{
    PDD_SURFCB_DESTROYSURFACE pfnDestroy = NULL;
    DD_DESTROYSURFACEDATA Data;

    if (!DDSURF_bBuffer(pSurf) && DDRAW_HOOKED(pdd->ddSurfaceCallbacks, DDHAL_SURFCB32_DESTROYSURFACE, DestroySurface))
        pfnDestroy = pdd->ddSurfaceCallbacks.DestroySurface;
    if (DDSURF_bBuffer(pSurf) && DDRAW_HOOKED(pdd->ddBufferCallbacks, DDHAL_EXEBUFCB32_DESTROYEXEBUF, DestroyD3DBuffer))
        pfnDestroy = pdd->ddBufferCallbacks.DestroyD3DBuffer;
    if (pfnDestroy == NULL)
        return FALSE;
    RtlZeroMemory(&Data, sizeof(Data));
    Data.lpDD = &pdd->ddGlobal;
    Data.lpDDSurface = &pSurf->ddLocal;
    pfnDestroy(&Data);
    return TRUE;
}

VOID
DDSURF_vReleaseMemory(
    _Inout_ PPDEVOBJ ppdev,
    _Inout_ PDDSURFOBJ pSurf)
{
    PENGDIRECTDRAW pdd = ppdev->pDirectDraw;
    BOOLEAN bTold = FALSE;
    HRESULT hr;

    if (pSurf->Memory == DdMemoryNone || pSurf->bLost)
        return;

    ASSERT(pdd != NULL);
    ASSERT(pdd->bEnabled);
    if (pdd->pVisible != NULL && (pdd->pVisible == pSurf || (pSurf->Memory == DdMemoryPrimary &&
                                  pdd->pVisible->Object.pLocal == pSurf->Object.pLocal)))
    {
        DDRAW_vShowGdiSurface(pdd);
    }

    DDSURF_vIncludePointer(ppdev, pSurf, TRUE);
    for (; pSurf->cLocks != 0; pSurf->cLocks--)
        DDSURF_vUnlockDriver(pdd, pSurf, &hr);

    if (pSurf->bNotifyDriver || (pSurf->bRegistered && !DDSURF_bSystem(pSurf)))
        bTold = DDSURF_bDestroyDriver(pdd, pSurf);
    if (pSurf->bRegistered && !bTold)
        DDSURF_vForget(pdd, pSurf);
    if (pSurf->Memory == DdMemoryHeap)
    {
        ASSERT(pSurf->pvm->lpHeap != NULL);
        VidMemFree(pSurf->pvm->lpHeap, pSurf->ddGlobal.fpHeapOffset);
    }

    pSurf->pvm = NULL;
    pSurf->ddLocal.dwReserved1 = 0;
    pSurf->ddGlobal.dwReserved1 = 0;
    pSurf->ddGlobal.fpVidMem = 0;
    pSurf->ddGlobal.fpHeapOffset = 0;
    pSurf->ddGlobal.lpVidMemHeap = NULL;
    pSurf->Memory = DdMemoryNone;
    pSurf->bNotifyDriver = FALSE;
    pSurf->bAgpView = FALSE;
    pSurf->bRegistered = FALSE;
}

BOOLEAN
DDSURF_bSetHandle(
    _Inout_ PDDSURFOBJ pSurf,
    _In_ DWORD dwHandle)
{
    PDDLOCALOBJ pLocal = pSurf->Object.pLocal;
    PDDSURFOBJ *ppNew;
    DWORD dwOld = pSurf->ddMore.dwSurfaceHandle;
    ULONG cNew;

    if (dwHandle == dwOld)
        return TRUE;
    if (dwHandle > DDSURF_MAX_HANDLE || pSurf->bRegistered)
        return FALSE;
    if (dwHandle >= pLocal->cSurfaceHandles && dwHandle != 0)
    {
        cNew = min(max(pLocal->cSurfaceHandles * 2, max(dwHandle + 1, DDHANDLE_GROWTH)), DDSURF_MAX_HANDLE + 1);
        ppNew = ExAllocatePoolZero(PagedPool, cNew * sizeof(*ppNew), GDITAG_DDRAW);
        if (ppNew == NULL)
            return FALSE;
        if (pLocal->ppSurfaceHandles != NULL)
        {
            RtlCopyMemory(ppNew, pLocal->ppSurfaceHandles, pLocal->cSurfaceHandles * sizeof(*ppNew));
            ExFreePoolWithTag(pLocal->ppSurfaceHandles, GDITAG_DDRAW);
        }
        pLocal->ppSurfaceHandles = ppNew;
        pLocal->cSurfaceHandles = cNew;
    }
    if (dwHandle != 0)
    {
        if (pLocal->ppSurfaceHandles[dwHandle] != NULL)
            return FALSE;
        pLocal->ppSurfaceHandles[dwHandle] = pSurf;
    }
    if (dwOld != 0)
    {
        ASSERT(pLocal->ppSurfaceHandles[dwOld] == pSurf);
        pLocal->ppSurfaceHandles[dwOld] = NULL;
    }
    pSurf->ddMore.dwSurfaceHandle = dwHandle;
    return TRUE;
}

VOID
DDSURF_vDelete(
    _Inout_ PPDEVOBJ ppdev,
    _Inout_ PDDSURFOBJ pSurf)
{
    ASSERT(pSurf->Object.pLocal->Process == PsGetCurrentProcess());
    DDSURF_vReleaseMemory(ppdev, pSurf);
    DDSURF_vFreeUserMemory(pSurf);
    if (!DDSURF_bSetHandle(pSurf, 0))
        ASSERT(FALSE);
    ASSERT(pSurf->cStaleLocks <= pSurf->Object.pLocal->cStaleLocks);
    pSurf->Object.pLocal->cStaleLocks -= pSurf->cStaleLocks;
    DDSURF_vDetachAll(pSurf);
    RemoveEntryList(&pSurf->Link);
    DDRAW_vLockTable();
    DDRAW_vFreeHandle(HandleToUlong(pSurf->Object.hObject) & DDHANDLE_INDEX_MASK, &pSurf->Object);
    pSurf->bDeleted = TRUE;
    pSurf->Object.pLocal = NULL;
    if (pSurf->cEngLocks != 0)
        pSurf = NULL;
    DDRAW_vUnlockTable();
    if (pSurf != NULL)
        ExFreePoolWithTag(pSurf, GDITAG_DDRAW);
}

PDDSURFOBJ
DDSURF_pCreate(
    _Inout_ PDDLOCALOBJ pLocal)
{
    PDDSURFOBJ pSurf;
    BOOLEAN bInserted;

    pSurf = ExAllocatePoolZero(PagedPool, sizeof(*pSurf), GDITAG_DDRAW);
    if (pSurf == NULL)
        return NULL;
    pSurf->Object.Type = DdSurface;
    pSurf->Object.pLocal = pLocal;
    pSurf->ddLocal.lpGbl = &pSurf->ddGlobal;
    pSurf->ddLocal.lpSurfMore = &pSurf->ddMore;
    DDRAW_vLockTable();
    bInserted = DDRAW_bInsertHandle(&pSurf->Object);
    DDRAW_vUnlockTable();
    if (!bInserted)
    {
        ExFreePoolWithTag(pSurf, GDITAG_DDRAW);
        return NULL;
    }
    InsertTailList(&pLocal->Surfaces, &pSurf->Link);
    return pSurf;
}

static
VOID
DDRAW_vReleaseAgpViews(
    _Inout_ PDDLOCALOBJ pLocal,
    _In_ BOOLEAN bStaleOnly)
{
    PDDAGPVIEW pView;
    PLIST_ENTRY ple = pLocal->AgpViews.Flink;

    while (ple != &pLocal->AgpViews)
    {
        pView = CONTAINING_RECORD(ple, DDAGPVIEW, Link);
        ple = ple->Flink;
        if (bStaleOnly && !pView->bStale)
            continue;
        RemoveEntryList(&pView->Link);
        pView->AgpServices.Agp.AgpReleaseVirtual(pView->AgpServices.Context, pView->pvContext);
        pView->AgpServices.Dereference(pView->AgpServices.Context);
        ExFreePoolWithTag(pView, GDITAG_DDRAW);
    }
}

static
PDDAGPVIEW
DDRAW_pMapAgpHeap(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDLOCALOBJ pLocal,
    _In_ PVIDEOMEMORY pvm)
{
    PDDAGPVIEW pView;
    PLIST_ENTRY ple;

    ASSERT(pLocal->Process == PsGetCurrentProcess());
    ASSERT(pvm->dwFlags & VIDMEM_ISHEAP);
    for (ple = pLocal->AgpViews.Flink; ple != &pLocal->AgpViews; ple = ple->Flink)
    {
        pView = CONTAINING_RECORD(ple, DDAGPVIEW, Link);
        if (pView->pvm == pvm && !pView->bStale)
            return pView;
    }

    pView = ExAllocatePoolZero(PagedPool, sizeof(*pView), GDITAG_DDRAW);
    if (pView == NULL)
        return NULL;
    pView->pvm = pvm;
    pView->AgpServices = pdd->AgpServices;
    pView->fpView = (FLATPTR)pView->AgpServices.Agp.AgpReserveVirtual(pView->AgpServices.Context, NtCurrentProcess(),
                                                                      pvm->lpHeap->pvPhysRsrv, &pView->pvContext);
    if (pView->fpView == 0)
    {
        WARN("The AGP memory heap was not mapped\n");
        ExFreePoolWithTag(pView, GDITAG_DDRAW);
        return NULL;
    }
    pView->AgpServices.Reference(pView->AgpServices.Context);
    InsertTailList(&pLocal->AgpViews, &pView->Link);
    return pView;
}

static
VOID
DDRAW_vReleaseStaleMapping(
    _Inout_ PDDLOCALOBJ pLocal)
{
    ASSERT(pLocal->Process == PsGetCurrentProcess());
    DDRAW_vReleaseAgpViews(pLocal, TRUE);
    if (!pLocal->bStale)
        return;
    pLocal->bStale = FALSE;
    ZwUnmapViewOfSection(NtCurrentProcess(), (PVOID)pLocal->fpStale);
    pLocal->fpStale = 0;
}

static
VOID
DDRAW_vUnmapMemory(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDLOCALOBJ pLocal)
{
    DD_MAPMEMORYDATA Data;

    ASSERT(pLocal->Process == PsGetCurrentProcess());
    if (!pLocal->bMapped)
        return;
    ASSERT(DDRAW_HOOKED(pdd->ddCallbacks, DDHAL_CB32_MAPMEMORY, MapMemory));
    RtlZeroMemory(&Data, sizeof(Data));
    Data.lpDD = &pdd->ddGlobal;
    Data.hProcess = NtCurrentProcess();
    Data.fpProcess = pLocal->fpProcess;
    pdd->ddCallbacks.MapMemory(&Data);
    pLocal->bMapped = FALSE;
    pLocal->fpProcess = 0;
}

static
BOOLEAN
DDRAW_bMapMemory(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDLOCALOBJ pLocal)
{
    DD_MAPMEMORYDATA Data;

    if (pLocal->bMapped)
        return TRUE;
    if (!DDRAW_HOOKED(pdd->ddCallbacks, DDHAL_CB32_MAPMEMORY, MapMemory))
        return FALSE;

    RtlZeroMemory(&Data, sizeof(Data));
    Data.lpDD = &pdd->ddGlobal;
    Data.bMap = TRUE;
    Data.hProcess = NtCurrentProcess();
    if (pdd->ddCallbacks.MapMemory(&Data) != DDHAL_DRIVER_HANDLED || Data.ddRVal != DD_OK || Data.fpProcess == 0)
    {
        ERR("The display driver did not map its memory\n");
        return FALSE;
    }
    pLocal->fpProcess = Data.fpProcess;
    pLocal->bMapped = TRUE;
    return TRUE;
}

static
VOID
DDRAW_vLeaveExclusiveMode(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDLOCALOBJ pLocal)
{
    DD_SETEXCLUSIVEMODEDATA Data;

    if (!pLocal->bExclusive)
        return;
    pLocal->bExclusive = FALSE;
    if (!DDRAW_HOOKED(pdd->ddNtCallbacks, DDHAL_NTCB32_SETEXCLUSIVEMODE, SetExclusiveMode))
        return;
    RtlZeroMemory(&Data, sizeof(Data));
    Data.lpDD = &pdd->ddGlobal;
    pdd->ddNtCallbacks.SetExclusiveMode(&Data);
}

/* The process may still write through its pointers, so its view of video memory stays until it recovers or exits */
static
VOID
DDRAW_vLose(
    _Inout_ PPDEVOBJ ppdev,
    _Inout_ PDDLOCALOBJ pLocal)
{
    PENGDIRECTDRAW pdd = ppdev->pDirectDraw;
    PDDSURFOBJ pSurf;
    PLIST_ENTRY ple;
    KAPC_STATE ApcState;
    BOOLEAN bAttach = pLocal->Process != PsGetCurrentProcess();

    ASSERT(pLocal->bActive);
    if (bAttach)
        KeStackAttachProcess(&pLocal->Process->Pcb, &ApcState);

    D3DOBJ_vLoseContexts(pdd, pLocal);
    DDRAW_vLeaveExclusiveMode(pdd, pLocal);
    if (pdd->pVisible != NULL && pdd->pVisible->Object.pLocal == pLocal)
        DDRAW_vShowGdiSurface(pdd);
    for (ple = pLocal->Surfaces.Flink; ple != &pLocal->Surfaces; ple = ple->Flink)
    {
        pSurf = CONTAINING_RECORD(ple, DDSURFOBJ, Link);
        if (pSurf->Memory == DdMemoryNone)
            continue;
        pSurf->cStaleLocks += pSurf->cLocks;
        pLocal->cStaleLocks += pSurf->cLocks;
        DDSURF_vReleaseMemory(ppdev, pSurf);
        pSurf->bLost = TRUE;
        pSurf->ddLocal.dwFlags |= DDRAWISURF_INVALID;
    }
    D3DOBJ_vDestroyLocal(pdd, pLocal);

    if (bAttach)
        KeUnstackDetachProcess(&ApcState);

    if (pLocal->bMapped)
    {
        if (!pLocal->bStale)
        {
            pLocal->bStale = TRUE;
            pLocal->fpStale = pLocal->fpProcess;
        }
        pLocal->bMapped = FALSE;
        pLocal->fpProcess = 0;
    }
    for (ple = pLocal->AgpViews.Flink; ple != &pLocal->AgpViews; ple = ple->Flink)
        CONTAINING_RECORD(ple, DDAGPVIEW, Link)->bStale = TRUE;
    pLocal->bActive = FALSE;
    DDRAW_vRemoveUser(ppdev);
}

VOID
DDRAW_vLoseSurfaces(
    _Inout_ PPDEVOBJ ppdev)
{
    PDDLOCALOBJ pLocal, pFound;
    PLIST_ENTRY ple;

    ASSERT(EngIsSemaphoreOwnedByCurrentThread(ppdev->hsemDevLock));
    if (ppdev->pDirectDraw == NULL)
        return;

    for (;;)
    {
        pFound = NULL;
        DDRAW_vLockTable();
        for (ple = gDdLocals.Flink; ple != &gDdLocals && pFound == NULL; ple = ple->Flink)
        {
            pLocal = CONTAINING_RECORD(ple, DDLOCALOBJ, Link);
            if (pLocal->ppdev == ppdev && pLocal->bActive)
                pFound = pLocal;
        }
        DDRAW_vUnlockTable();
        if (pFound == NULL)
            break;
        DDRAW_vLose(ppdev, pFound);
    }
    ASSERT(ppdev->pDirectDraw->cUsers == 0);
}

/* The caller releases the reference of the object on the PDEV once the device lock is free */
static
VOID
DDRAW_vDeleteLocal(
    _Inout_ PPDEVOBJ ppdev,
    _Inout_ PDDLOCALOBJ pLocal)
{
    PENGDIRECTDRAW pdd = ppdev->pDirectDraw;

    ASSERT(pLocal->ppdev == ppdev);
    if (pLocal->bActive)
        D3DOBJ_vLoseContexts(pdd, pLocal);
    D3DOBJ_vDeleteContexts(pLocal);
    if (pLocal->bActive)
    {
        DDRAW_vLeaveExclusiveMode(pdd, pLocal);
        if (pdd->pVisible != NULL && pdd->pVisible->Object.pLocal == pLocal)
            DDRAW_vShowGdiSurface(pdd);
    }
    while (!IsListEmpty(&pLocal->Surfaces))
        DDSURF_vDelete(ppdev, CONTAINING_RECORD(pLocal->Surfaces.Flink, DDSURFOBJ, Link));
    ASSERT(pLocal->cStaleLocks == 0);
    DDRAW_vReleaseStaleMapping(pLocal);
    DDRAW_vReleaseAgpViews(pLocal, FALSE);
    if (pLocal->bActive)
    {
        D3DOBJ_vDestroyLocal(pdd, pLocal);
        DDRAW_vUnmapMemory(pdd, pLocal);
        DDRAW_vRemoveUser(ppdev);
    }
    DDRAW_vRemoveHandle(&pLocal->Object);
    DDRAW_vLockTable();
    RemoveEntryList(&pLocal->Link);
    DDRAW_vUnlockTable();
    if (pLocal->ppSurfaceHandles != NULL)
        ExFreePoolWithTag(pLocal->ppSurfaceHandles, GDITAG_DDRAW);
    ExFreePoolWithTag(pLocal, GDITAG_DDRAW);
}

VOID
DDRAW_vCleanupProcess(VOID)
{
    PDDLOCALOBJ pLocal;
    PLIST_ENTRY ple;
    HANDLE hLocal;
    PPDEVOBJ ppdev;

    for (;;)
    {
        hLocal = NULL;
        DDRAW_vLockTable();
        for (ple = gDdLocals.Flink; ple != &gDdLocals && hLocal == NULL; ple = ple->Flink)
        {
            pLocal = CONTAINING_RECORD(ple, DDLOCALOBJ, Link);
            if (pLocal->Process == PsGetCurrentProcess())
                hLocal = pLocal->Object.hObject;
        }
        DDRAW_vUnlockTable();
        if (hLocal == NULL)
            break;
        pLocal = DDRAW_pvLock(hLocal, DdDirectDraw, &ppdev);
        if (pLocal != NULL)
        {
            DDRAW_vDeleteLocal(ppdev, pLocal);
            DDRAW_vUnlock(ppdev);
            PDEVOBJ_vRelease(ppdev);
        }
    }
}

static
DWORD
DDSURF_dwHeapAlignment(
    _In_ PENGDIRECTDRAW pdd,
    _In_ DWORD dwCaps)
{
    const VIDEOMEMORYINFO *pvmi = &pdd->ddHalInfo.vmiData;

    if (dwCaps & DDSCAPS_OVERLAY)
        return pvmi->dwOverlayAlign;
    if (dwCaps & DDSCAPS_ZBUFFER)
        return pvmi->dwZBufferAlign;
    if (dwCaps & DDSCAPS_TEXTURE)
        return pvmi->dwTextureAlign;
    if (dwCaps & DDSCAPS_ALPHA)
        return pvmi->dwAlphaAlign;
    return pvmi->dwOffscreenAlign;
}

static
FLATPTR
DDRAW_fpAllocate(
    _Inout_ PENGDIRECTDRAW pdd,
    _In_ DWORD dwCaps,
    _In_ DWORD cjWidth,
    _In_ DWORD cLines,
    _Out_ PLONG plPitch,
    _Out_ PVIDEOMEMORY *ppvm)
{
    SURFACEALIGNMENT Alignment;
    DWORD dwAlignment = DDSURF_dwHeapAlignment(pdd, dwCaps), dwForbidden, i, iPass;
    PVIDEOMEMORY pvm;
    FLATPTR fp;

    for (iPass = 0; iPass < 2; iPass++)
    {
        for (i = 0; i < pdd->cHeaps; i++)
        {
            pvm = &pdd->pvmList[i];
            dwForbidden = iPass == 0 ? pvm->ddsCaps.dwCaps : pvm->ddsCapsAlt.dwCaps;
            if (!(pvm->dwFlags & VIDMEM_ISHEAP) || (dwForbidden & dwCaps) ||
                !(pvm->dwFlags & VIDMEM_ISNONLOCAL) != !(dwCaps & DDSCAPS_NONLOCALVIDMEM))
            {
                continue;
            }
            RtlZeroMemory(&Alignment, sizeof(Alignment));
            if (pvm->dwFlags & VIDMEM_ISRECTANGULAR)
            {
                Alignment.Rectangular.dwXAlignment = dwAlignment;
            }
            else
            {
                Alignment.Linear.dwStartAlignment = dwAlignment;
                Alignment.Linear.dwPitchAlignment = dwAlignment;
            }
            fp = VIDMEM_fpAllocate(pvm->lpHeap, cjWidth, cLines, &Alignment, plPitch, NULL);
            if (fp != 0)
            {
                *ppvm = pvm;
                return fp;
            }
        }
    }
    return 0;
}

static
FLATPTR
DDRAW_fpAllocateEvicting(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pSurf,
    _In_ DWORD cjWidth,
    _In_ DWORD cLines,
    _Out_ PLONG plPitch,
    _Out_ PVIDEOMEMORY *ppvm)
{
    DWORD dwCaps = pSurf->ddLocal.ddsCaps.dwCaps;
    DD_FREEDRIVERMEMORYDATA Data;
    FLATPTR fp;
    ULONG i;

    fp = DDRAW_fpAllocate(pdd, dwCaps, cjWidth, cLines, plPitch, ppvm);
    if (fp != 0 || (dwCaps & DDSCAPS_NONLOCALVIDMEM))
        return fp;
    if (DDRAW_HOOKED(pdd->ddNtCallbacks, DDHAL_NTCB32_FREEDRIVERMEMORY, FreeDriverMemory))
    {
        for (i = 0; fp == 0 && i < DDSURF_FREE_RETRIES; i++)
        {
            RtlZeroMemory(&Data, sizeof(Data));
            Data.lpDD = &pdd->ddGlobal;
            Data.lpDDSurface = &pSurf->ddLocal;
            if (pdd->ddNtCallbacks.FreeDriverMemory(&Data) != DDHAL_DRIVER_HANDLED || Data.ddRVal != DD_OK)
                break;
            fp = DDRAW_fpAllocate(pdd, dwCaps, cjWidth, cLines, plPitch, ppvm);
        }
    }
    if (fp == 0 && !IsListEmpty(&pdd->ppdev->DeviceBitmapList))
    {
        DEVBMP_cConvertAllToDib(pdd->ppdev);
        fp = DDRAW_fpAllocate(pdd, dwCaps, cjWidth, cLines, plPitch, ppvm);
    }
    return fp;
}

static
BOOLEAN
DDRAW_bSamePixelFormat(
    _In_ const DDPIXELFORMAT *pFormat,
    _In_ const DDPIXELFORMAT *pOther)
{
    if (pFormat->dwFlags != pOther->dwFlags)
        return FALSE;
    if (pFormat->dwFlags & DDPF_FOURCC)
        return pFormat->dwFourCC == pOther->dwFourCC;
    return pFormat->dwRGBBitCount == pOther->dwRGBBitCount &&
           pFormat->dwRBitMask == pOther->dwRBitMask &&
           pFormat->dwGBitMask == pOther->dwGBitMask &&
           pFormat->dwBBitMask == pOther->dwBBitMask;
}

static
HRESULT
DDRAW_hrCanCreate(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ DDSURFACEDESC *pDesc,
    _Out_ PDWORD pdwResult)
{
    DD_CANCREATESURFACEDATA Data;

    *pdwResult = DDHAL_DRIVER_NOTHANDLED;
    if (!DDRAW_HOOKED(pdd->ddCallbacks, DDHAL_CB32_CANCREATESURFACE, CanCreateSurface))
        return DD_OK;

    RtlZeroMemory(&Data, sizeof(Data));
    Data.lpDD = &pdd->ddGlobal;
    Data.lpDDSurfaceDesc = pDesc;
    Data.bIsDifferentPixelFormat = (pDesc->dwFlags & DDSD_PIXELFORMAT) &&
                                   !DDRAW_bSamePixelFormat(&pDesc->ddpfPixelFormat, &pdd->ddHalInfo.vmiData.ddpfDisplay);
    *pdwResult = pdd->ddCallbacks.CanCreateSurface(&Data);
    return *pdwResult == DDHAL_DRIVER_HANDLED ? Data.ddRVal : DD_OK;
}

static
VOID
DDSURF_vDescribePrimary(
    _In_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pSurf)
{
    const VIDEOMEMORYINFO *pvmi = &pdd->ddHalInfo.vmiData;

    pSurf->ddGlobal.wWidth = pvmi->dwDisplayWidth;
    pSurf->ddGlobal.wHeight = pvmi->dwDisplayHeight;
    pSurf->ddGlobal.lPitch = pvmi->lDisplayPitch;
    pSurf->ddGlobal.ddpfSurface = pvmi->ddpfDisplay;
    pSurf->ddGlobal.fpVidMem = pvmi->fpPrimary;
    pSurf->ddGlobal.fpHeapOffset = pvmi->fpPrimary;
    pSurf->ddLocal.ddsCaps.dwCaps |= DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM | DDSCAPS_VISIBLE;
    pSurf->ddLocal.dwFlags |= DDRAWISURF_FRONTBUFFER;
}

static
PVIDEOMEMORY
DDRAW_pFindAgpHeap(
    _In_ PENGDIRECTDRAW pdd,
    _In_ FLATPTR fp)
{
    PVIDEOMEMORY pvm;
    DWORD i;

    for (i = 0; i < pdd->cHeaps; i++)
    {
        pvm = &pdd->pvmList[i];
        if ((pvm->dwFlags & VIDMEM_ISHEAP) && (pvm->dwFlags & VIDMEM_ISNONLOCAL) && fp >= pvm->fpStart && fp <= pvm->fpEnd)
            return pvm;
    }
    return NULL;
}

/* Drivers write to AGP surfaces through fpVidMem, so it is an address of the process that owns the surface */
static
BOOLEAN
DDSURF_bMapAgp(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pSurf,
    _In_ PVIDEOMEMORY pvm,
    _In_ FLATPTR fp)
{
    PDDAGPVIEW pView = DDRAW_pMapAgpHeap(pdd, pSurf->Object.pLocal, pvm);

    ASSERT(fp >= pvm->fpStart);
    ASSERT(fp <= pvm->fpEnd);
    if (pView == NULL)
        return FALSE;
    pSurf->ddGlobal.fpHeapOffset = fp;
    pSurf->ddGlobal.fpVidMem = pView->fpView + (fp - pvm->fpStart);
    pSurf->bAgpView = TRUE;
    return TRUE;
}

static
HRESULT
DDSURF_hrCheckCaps(
    _In_ PENGDIRECTDRAW pdd,
    _In_ DWORD dwCaps)
{
    if (dwCaps & DDSURF_UNSUPPORTED_CAPS)
        return DDERR_UNSUPPORTED;
    if (dwCaps & DDSCAPS_SYSTEMMEMORY)
    {
        if (!pdd->b3d)
            return DDERR_UNSUPPORTED;
        return (dwCaps & DDSURF_VIDEO_CAPS) ? DDERR_INVALIDCAPS : DD_OK;
    }
    if (!(dwCaps & DDSCAPS_NONLOCALVIDMEM))
        return DD_OK;
    if (dwCaps & (DDSCAPS_LOCALVIDMEM | DDSCAPS_PRIMARYSURFACE))
        return DDERR_INVALIDCAPS;
    return pdd->cAgpHeaps != 0 ? DD_OK : DDERR_NONONLOCALVIDMEM;
}

static
BOOLEAN
DDSURF_bFormatLayout(
    _In_ const DDPIXELFORMAT *pFormat,
    _In_ DWORD cx,
    _In_ DWORD cy,
    _Out_ PULONGLONG pcjLine,
    _Out_ PDWORD pcLines,
    _Out_ PBOOLEAN pbLinear)
{
    DWORD cBits = 0, cjBlock = 0;

    *pbLinear = FALSE;
    *pcLines = cy;
    if (!(pFormat->dwFlags & DDPF_FOURCC))
    {
        cBits = pFormat->dwRGBBitCount;
        *pcjLine = ((ULONGLONG)cx * cBits + 31) / 32 * sizeof(ULONG);
        return cBits != 0 && cBits <= 32;
    }

    switch (pFormat->dwFourCC)
    {
        case MAKEFOURCC('D', 'X', 'T', '1'):
            cjBlock = 8;
            break;
        case MAKEFOURCC('D', 'X', 'T', '2'):
        case MAKEFOURCC('D', 'X', 'T', '3'):
        case MAKEFOURCC('D', 'X', 'T', '4'):
        case MAKEFOURCC('D', 'X', 'T', '5'):
            cjBlock = 16;
            break;
        case MAKEFOURCC('Y', 'U', 'Y', '2'):
        case MAKEFOURCC('U', 'Y', 'V', 'Y'):
        case DDSURF_FORMAT_R16F:
            cBits = 16;
            break;
        case DDSURF_FORMAT_G16R16F:
        case DDSURF_FORMAT_R32F:
            cBits = 32;
            break;
        case DDSURF_FORMAT_A16B16G16R16:
        case DDSURF_FORMAT_Q16W16V16U16:
        case DDSURF_FORMAT_A16B16G16R16F:
        case DDSURF_FORMAT_G32R32F:
            cBits = 64;
            break;
        case DDSURF_FORMAT_A32B32G32R32F:
            cBits = 128;
            break;
        default:
            return FALSE;
    }
    if (cjBlock != 0)
    {
        *pbLinear = TRUE;
        *pcjLine = (ULONGLONG)((cx + 3) / 4) * cjBlock;
        *pcLines = (cy + 3) / 4;
        return TRUE;
    }
    *pcjLine = ((ULONGLONG)cx * cBits + 31) / 32 * sizeof(ULONG);
    return TRUE;
}

static
BOOLEAN
DDSURF_bValidSize(
    _In_ PDDSURFOBJ pSurf)
{
    return pSurf->ddGlobal.wWidth != 0 && pSurf->ddGlobal.wWidth <= DDSURF_MAX_DIMENSION &&
           pSurf->ddGlobal.wHeight != 0 && pSurf->ddGlobal.wHeight <= DDSURF_MAX_DIMENSION;
}

static
VOID
DDSURF_vDefaultFormat(
    _In_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pSurf)
{
    if (!(pSurf->ddLocal.dwFlags & DDRAWISURF_HASPIXELFORMAT) || pSurf->ddGlobal.ddpfSurface.dwSize == 0)
        pSurf->ddGlobal.ddpfSurface = pdd->ddHalInfo.vmiData.ddpfDisplay;
    pSurf->ddGlobal.ddpfSurface.dwSize = sizeof(pSurf->ddGlobal.ddpfSurface);
}

static
HRESULT
DDSURF_hrPlaceSystem(
    _In_ PENGDIRECTDRAW pdd,
    _Inout_updates_(cSurf) PDDSURFOBJ *apSurf,
    _In_ DWORD cSurf)
{
    ULONGLONG cjLine, cjSlice, cjTotal = 0;
    PDD_SURFACE_GLOBAL pGlobal;
    PDDUSERMEMORY pUser;
    DWORD i, cLines, cDepth;
    BOOLEAN bLinear;
    HRESULT hr;

    ASSERT(cSurf != 0);
    for (i = 0; i < cSurf; i++)
    {
        pGlobal = &apSurf[i]->ddGlobal;
        ASSERT(apSurf[i]->Memory == DdMemoryNone);
        hr = DDSURF_hrCheckCaps(pdd, apSurf[i]->ddLocal.ddsCaps.dwCaps);
        if (hr != DD_OK)
            return hr;
        if (!DDSURF_bSystem(apSurf[i]))
            return DDERR_INVALIDCAPS;
        if (!DDSURF_bValidSize(apSurf[i]))
            return DDERR_INVALIDPARAMS;
        DDSURF_vDefaultFormat(pdd, apSurf[i]);
        if (!DDSURF_bFormatLayout(&pGlobal->ddpfSurface, pGlobal->wWidth, pGlobal->wHeight, &cjLine, &cLines, &bLinear))
            return DDERR_INVALIDPIXELFORMAT;
        cDepth = 1;
        if (apSurf[i]->ddMore.ddsCapsEx.dwCaps2 & DDSCAPS2_VOLUME)
            cDepth = apSurf[i]->ddMore.ddsCapsEx.dwVolumeDepth;
        if (cDepth == 0 || cDepth > DDSURF_MAX_DIMENSION)
            return DDERR_INVALIDPARAMS;
        cjSlice = cjLine * cLines;
        if (cjSlice > DDSURF_MAX_MEMORY || cjSlice * cDepth > DDSURF_MAX_MEMORY - cjTotal)
            return DDERR_OUTOFMEMORY;
        pGlobal->lPitch = (LONG)(bLinear ? cjSlice : cjLine);
        pGlobal->lSlicePitch = cDepth != 1 ? (LONG)cjSlice : 0;
        pGlobal->fpHeapOffset = (FLATPTR)cjTotal;
        cjTotal += ALIGN_UP_BY(cjSlice * cDepth, 16);
        if (cjTotal > DDSURF_MAX_MEMORY)
            return DDERR_OUTOFMEMORY;
    }

    pUser = DDRAW_pAllocateUserMemory((ULONG)cjTotal, cSurf);
    if (pUser == NULL)
        return DDERR_OUTOFMEMORY;
    for (i = 0; i < cSurf; i++)
    {
        ASSERT(apSurf[i]->pUser == NULL);
        apSurf[i]->ddGlobal.fpVidMem = (FLATPTR)pUser->pv + apSurf[i]->ddGlobal.fpHeapOffset;
        apSurf[i]->ddGlobal.fpHeapOffset = 0;
        apSurf[i]->pUser = pUser;
        apSurf[i]->Memory = DdMemoryUser;
    }
    return DD_OK;
}

BOOLEAN
DDSURF_bMapDriverMemory(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pSurf)
{
    PDD_SURFACE_GLOBAL pGlobal = &pSurf->ddGlobal;
    PVIDEOMEMORY pvm = NULL;

    pGlobal->fpHeapOffset = pGlobal->fpVidMem;
    pSurf->Memory = DdMemoryDriver;
    pSurf->bNotifyDriver = TRUE;
    if (pSurf->ddLocal.ddsCaps.dwCaps & DDSCAPS_NONLOCALVIDMEM)
        pvm = DDRAW_pFindAgpHeap(pdd, pGlobal->fpVidMem);
    return pvm == NULL || DDSURF_bMapAgp(pdd, pSurf, pvm, pGlobal->fpVidMem);
}

static
HRESULT
DDSURF_hrPrepareVideo(
    _In_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pSurf)
{
    PDD_SURFACE_GLOBAL pGlobal = &pSurf->ddGlobal;
    ULONGLONG ullLine = 0;
    DWORD cBits;
    HRESULT hr;

    ASSERT(pSurf->Memory == DdMemoryNone);
    ASSERT(!pSurf->bNotifyDriver);

    hr = DDSURF_hrCheckCaps(pdd, pSurf->ddLocal.ddsCaps.dwCaps);
    if (hr != DD_OK)
        return hr;
    if (DDSURF_bSystem(pSurf))
        return DDERR_INVALIDCAPS;
    if (!DDSURF_bValidSize(pSurf))
        return DDERR_INVALIDPARAMS;
    DDSURF_vDefaultFormat(pdd, pSurf);
    pSurf->ddLocal.ddsCaps.dwCaps |= DDSCAPS_VIDEOMEMORY |
                                     ((pSurf->ddLocal.ddsCaps.dwCaps & DDSCAPS_NONLOCALVIDMEM) ? 0 : DDSCAPS_LOCALVIDMEM);
    if (!(pGlobal->ddpfSurface.dwFlags & DDPF_FOURCC))
    {
        cBits = pGlobal->ddpfSurface.dwRGBBitCount;
        if (cBits == 0 || cBits > 32)
            return DDERR_INVALIDPIXELFORMAT;
        ullLine = ((ULONGLONG)pGlobal->wWidth * cBits + 31) / 32 * sizeof(ULONG);
        ASSERT(ullLine <= MAXLONG);
    }

    pGlobal->lPitch = (LONG)ullLine;
    pGlobal->fpVidMem = 0;
    pGlobal->fpHeapOffset = 0;
    pGlobal->dwBlockSizeX = 0;
    pGlobal->dwBlockSizeY = 0;
    pSurf->pvm = NULL;
    return DD_OK;
}

VOID
DDSURF_vAbandon(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pSurf)
{
    ASSERT(pSurf->Memory == DdMemoryNone);
    pSurf->ddGlobal.fpVidMem = 0;
    if (pSurf->bNotifyDriver)
        DDSURF_bDestroyDriver(pdd, pSurf);
    pSurf->bNotifyDriver = FALSE;
    pSurf->ddGlobal.fpVidMem = 0;
    pSurf->ddGlobal.dwReserved1 = 0;
    pSurf->ddLocal.dwReserved1 = 0;
}

HRESULT
DDSURF_hrPlaceHeap(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pSurf,
    _In_ LONG lLine)
{
    PDD_SURFACE_GLOBAL pGlobal = &pSurf->ddGlobal;
    BOOLEAN bFourCC = (pGlobal->ddpfSurface.dwFlags & DDPF_FOURCC) != 0, bAsked = pSurf->bNotifyDriver;
    BOOLEAN bNonlocal = (pSurf->ddLocal.ddsCaps.dwCaps & DDSCAPS_NONLOCALVIDMEM) != 0;
    DWORD cjWidth, cLines, cBits = pGlobal->ddpfSurface.dwRGBBitCount;
    LONG lPitch = lLine, lDriverPitch = pGlobal->lPitch, lDisplayPitch;
    FLATPTR fp;

    if (pGlobal->fpVidMem == DDHAL_PLEASEALLOC_USERMEM)
    {
        ASSERT(pSurf->pUser == NULL);
        pSurf->pUser = pGlobal->dwUserMemSize != 0 ? DDRAW_pAllocateUserMemory(pGlobal->dwUserMemSize, 1) : NULL;
        if (pSurf->pUser == NULL)
            return DDERR_OUTOFMEMORY;
        pGlobal->fpVidMem = (FLATPTR)pSurf->pUser->pv;
        pSurf->Memory = DdMemoryUser;
        return DD_OK;
    }

    cjWidth = bAsked ? pGlobal->dwBlockSizeX : (DWORD)lPitch;
    cLines = bAsked ? pGlobal->dwBlockSizeY : pGlobal->wHeight;
    fp = DDRAW_fpAllocateEvicting(pdd, pSurf, cjWidth, cLines, &lPitch, &pSurf->pvm);
    if (fp == 0)
        return DDERR_OUTOFVIDEOMEMORY;
    if (bNonlocal && !DDSURF_bMapAgp(pdd, pSurf, pSurf->pvm, fp))
    {
        VidMemFree(pSurf->pvm->lpHeap, fp);
        pSurf->pvm = NULL;
        return DDERR_OUTOFMEMORY;
    }
    if (!bNonlocal)
    {
        pGlobal->fpVidMem = fp;
        pGlobal->fpHeapOffset = fp;
    }
    pGlobal->lpVidMemHeap = pSurf->pvm;
    if (!bAsked || (!bFourCC && lDriverPitch == lLine && cLines == pGlobal->wHeight))
        pGlobal->lPitch = lPitch;
    lDisplayPitch = pdd->ddHalInfo.vmiData.lDisplayPitch;
    if (lDisplayPitch > 0 && !bFourCC && !bNonlocal && cBits >= 8)
    {
        pGlobal->yHint = (LONG)(fp / (ULONG)lDisplayPitch);
        pGlobal->xHint = (LONG)(fp % (ULONG)lDisplayPitch / (cBits / 8));
    }
    pSurf->Memory = DdMemoryHeap;
    return DD_OK;
}

static
HRESULT
DDSURF_hrPlace(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_updates_(cSurf) PDDSURFOBJ *apSurf,
    _In_ DWORD cSurf,
    _Inout_ DDSURFACEDESC *pDesc)
{
    PDD_SURFACE_LOCAL apList[DDSURF_MAX_CHAIN];
    LONG alLine[DDSURF_MAX_CHAIN];
    DWORD dwResult = DDHAL_DRIVER_NOTHANDLED, i;
    DD_CREATESURFACEDATA Data;
    BOOLEAN bPrimary;
    HRESULT hr;

    ASSERT(cSurf != 0);
    ASSERT(cSurf <= DDSURF_MAX_CHAIN);
    if (DDSURF_bSystem(apSurf[0]))
        return DDSURF_hrPlaceSystem(pdd, apSurf, cSurf);
    bPrimary = cSurf == 1 && (apSurf[0]->ddLocal.ddsCaps.dwCaps & DDSCAPS_PRIMARYSURFACE);
    for (i = 0; i < cSurf; i++)
    {
        hr = bPrimary ? DDSURF_hrCheckCaps(pdd, apSurf[i]->ddLocal.ddsCaps.dwCaps) : DDSURF_hrPrepareVideo(pdd, apSurf[i]);
        if (hr != DD_OK)
            return hr;
        if (bPrimary)
            DDSURF_vDescribePrimary(pdd, apSurf[i]);
        apList[i] = &apSurf[i]->ddLocal;
        alLine[i] = apSurf[i]->ddGlobal.lPitch;
    }

    pDesc->dwSize = sizeof(*pDesc);
    pDesc->dwFlags |= DDSD_CAPS | DDSD_HEIGHT | DDSD_WIDTH | DDSD_PIXELFORMAT;
    pDesc->dwFlags &= ~DDSD_LPSURFACE;
    pDesc->lpSurface = NULL;
    pDesc->dwWidth = apSurf[0]->ddGlobal.wWidth;
    pDesc->dwHeight = apSurf[0]->ddGlobal.wHeight;
    pDesc->lPitch = alLine[0];
    pDesc->ddpfPixelFormat = apSurf[0]->ddGlobal.ddpfSurface;
    pDesc->ddsCaps = apSurf[0]->ddLocal.ddsCaps;

    hr = DDRAW_hrCanCreate(pdd, pDesc, &dwResult);
    if (hr != DD_OK)
        return hr;

    dwResult = DDHAL_DRIVER_NOTHANDLED;
    if (DDRAW_HOOKED(pdd->ddCallbacks, DDHAL_CB32_CREATESURFACE, CreateSurface))
    {
        RtlZeroMemory(&Data, sizeof(Data));
        Data.lpDD = &pdd->ddGlobal;
        Data.lpDDSurfaceDesc = pDesc;
        Data.lplpSList = apList;
        Data.dwSCnt = cSurf;
        dwResult = pdd->ddCallbacks.CreateSurface(&Data);
        if (dwResult == DDHAL_DRIVER_HANDLED && Data.ddRVal != DD_OK)
            return Data.ddRVal;
    }

    if (bPrimary)
    {
        /* The screen has its memory already: the driver is asked only so that it can attach its own data */
        if (dwResult != DDHAL_DRIVER_HANDLED)
            DDSURF_vDescribePrimary(pdd, apSurf[0]);
        apSurf[0]->bNotifyDriver = dwResult == DDHAL_DRIVER_HANDLED;
        apSurf[0]->Memory = DdMemoryPrimary;
        return DD_OK;
    }

    for (i = 0; i < cSurf; i++)
    {
        if (dwResult == DDHAL_DRIVER_HANDLED)
        {
            if (!DDSURF_bMapDriverMemory(pdd, apSurf[i]))
                hr = DDERR_OUTOFMEMORY;
            continue;
        }
        apSurf[i]->bNotifyDriver = apSurf[i]->ddGlobal.fpVidMem == DDHAL_PLEASEALLOC_BLOCKSIZE ||
                                   apSurf[i]->ddGlobal.fpVidMem == DDHAL_PLEASEALLOC_USERMEM;
        if (hr == DD_OK)
            hr = DDSURF_hrPlaceHeap(pdd, apSurf[i], alLine[i]);
        if (hr != DD_OK)
            DDSURF_vAbandon(pdd, apSurf[i]);
    }
    return hr;
}

HANDLE
APIENTRY
NtGdiDdCreateDirectDrawObject(
    _In_ HDC hdc)
{
    PDDLOCALOBJ pLocal;
    PPDEVOBJ ppdev = NULL;
    HANDLE hLocal = NULL;
    BOOLEAN bInserted = FALSE;
    PDC pdc;

    pdc = DC_LockDc(hdc);
    if (pdc == NULL)
        return NULL;
    if (pdc->dctype == DCTYPE_DIRECT && pdc->ppdev->pldev->ldevtype == LDEV_DEVICE_DISPLAY)
    {
        ppdev = pdc->ppdev;
        PDEVOBJ_vReference(ppdev);
    }
    DC_UnlockDc(pdc);
    if (ppdev == NULL)
        return NULL;

    pLocal = ExAllocatePoolZero(PagedPool, sizeof(*pLocal), GDITAG_DDRAW);
    if (pLocal == NULL)
    {
        PDEVOBJ_vRelease(ppdev);
        return NULL;
    }
    pLocal->Object.Type = DdDirectDraw;
    pLocal->Object.pLocal = pLocal;
    pLocal->Process = PsGetCurrentProcess();
    pLocal->ppdev = ppdev;
    InitializeListHead(&pLocal->Surfaces);
    InitializeListHead(&pLocal->Contexts);
    InitializeListHead(&pLocal->AgpViews);

    EngAcquireSemaphore(ppdev->hsemDevLock);
    if (DDRAW_bAddUser(ppdev))
    {
        pLocal->bActive = TRUE;
        pLocal->ddLocal.lpGbl = &ppdev->pDirectDraw->ddGlobal;
        DDRAW_vLockTable();
        bInserted = DDRAW_bInsertHandle(&pLocal->Object);
        if (bInserted)
        {
            InsertTailList(&gDdLocals, &pLocal->Link);
            hLocal = pLocal->Object.hObject;
        }
        DDRAW_vUnlockTable();
        if (!bInserted)
            DDRAW_vRemoveUser(ppdev);
    }
    EngReleaseSemaphore(ppdev->hsemDevLock);

    if (!bInserted)
    {
        ExFreePoolWithTag(pLocal, GDITAG_DDRAW);
        PDEVOBJ_vRelease(ppdev);
    }
    return hLocal;
}

BOOL
APIENTRY
NtGdiDdDeleteDirectDrawObject(
    _In_ HANDLE hDirectDrawLocal)
{
    PPDEVOBJ ppdev;
    PDDLOCALOBJ pLocal = DDRAW_pvLock(hDirectDrawLocal, DdDirectDraw, &ppdev);

    if (pLocal == NULL)
        return FALSE;
    DDRAW_vDeleteLocal(ppdev, pLocal);
    DDRAW_vUnlock(ppdev);
    PDEVOBJ_vRelease(ppdev);
    return TRUE;
}

BOOL
APIENTRY
NtGdiDdReenableDirectDrawObject(
    _In_ HANDLE hDirectDrawLocal,
    _Inout_ BOOL *pubNewMode)
{
    PPDEVOBJ ppdev;
    PDDLOCALOBJ pLocal = DDRAW_pvLock(hDirectDrawLocal, DdDirectDraw, &ppdev);
    BOOL bNewMode = FALSE, bSuccess;

    if (pLocal == NULL)
        return FALSE;
    if (!pLocal->bActive && DDRAW_bAddUser(ppdev))
    {
        pLocal->bActive = TRUE;
        pLocal->ddLocal.lpGbl = &ppdev->pDirectDraw->ddGlobal;
        bNewMode = TRUE;
        if (pLocal->cStaleLocks == 0)
            DDRAW_vReleaseStaleMapping(pLocal);
    }
    bSuccess = pLocal->bActive;
    DDRAW_vUnlock(ppdev);
    return bSuccess && DDRAW_bReturn(pubNewMode, &bNewMode, sizeof(bNewMode));
}

BOOL
APIENTRY
NtGdiDdQueryDirectDrawObject(
    _In_ HANDLE hDirectDrawLocal,
    _Out_ DD_HALINFO *pHalInfo,
    _Out_writes_(3) DWORD *pCallBackFlags,
    _Out_opt_ LPD3DNTHAL_CALLBACKS puD3dCallbacks,
    _Out_opt_ LPD3DNTHAL_GLOBALDRIVERDATA puD3dDriverData,
    _Out_opt_ PDD_D3DBUFCALLBACKS puD3dBufferCallbacks,
    _Out_opt_ LPDDSURFACEDESC puD3dTextureFormats,
    _Out_ DWORD *puNumHeaps,
    _Out_opt_ VIDEOMEMORY *puvmList,
    _Out_ DWORD *puNumFourCC,
    _Out_opt_ DWORD *puFourCC)
{
    PPDEVOBJ ppdev;
    PDDLOCALOBJ pLocal;
    PENGDIRECTDRAW pdd;
    DD_HALINFO HalInfo;
    DWORD adwFlags[3], cHeaps = 0, cFourCC = 0, i;
    PVIDEOMEMORY pvmList = NULL;
    PDWORD pdwFourCC = NULL;
    BOOLEAN bSuccess = FALSE;
    D3DNTHAL_CALLBACKS Callbacks;
    D3DNTHAL_GLOBALDRIVERDATA Global;
    DD_D3DBUFCALLBACKS Buffers;
    LPDDSURFACEDESC pFormats = NULL;
    SIZE_T cjFormats = 0;

    pLocal = DDRAW_pvLock(hDirectDrawLocal, DdDirectDraw, &ppdev);
    if (pLocal == NULL)
        return FALSE;
    if (pLocal->bActive)
    {
        pdd = ppdev->pDirectDraw;
        HalInfo = pdd->ddHalInfo;
        HalInfo.vmiData.pvPrimary = NULL;
        HalInfo.GetDriverInfo = NULL;
        HalInfo.lpD3DGlobalDriverData = NULL;
        HalInfo.lpD3DHALCallbacks = NULL;
        HalInfo.lpD3DBufCallbacks = NULL;
        if (!pdd->b3d)
            HalInfo.ddCaps.dwCaps &= ~DDCAPS_3D;
        D3DOBJ_vDescribe(pdd, &Callbacks, &Global, &Buffers);
        if (puD3dTextureFormats != NULL && Global.dwNumTextureFormats != 0)
        {
            cjFormats = Global.dwNumTextureFormats * sizeof(*pFormats);
            pFormats = ExAllocatePoolZero(PagedPool, cjFormats, GDITAG_DDRAW);
            if (pFormats != NULL)
                RtlCopyMemory(pFormats, pdd->d3dGlobal.lpTextureFormats, cjFormats);
        }
        if (pdd->cAgpHeaps == 0)
            HalInfo.ddCaps.dwCaps2 &= ~(DDCAPS2_NONLOCALVIDMEM | DDCAPS2_NONLOCALVIDMEMCAPS);
        adwFlags[0] = pdd->ddCallbacks.dwFlags;
        adwFlags[1] = pdd->ddSurfaceCallbacks.dwFlags;
        adwFlags[2] = pdd->ddPaletteCallbacks.dwFlags;
        cHeaps = pdd->cHeaps;
        cFourCC = pdd->cFourCC;
        bSuccess = cjFormats == 0 || pFormats != NULL;
        if (puvmList != NULL && cHeaps != 0)
        {
            pvmList = ExAllocatePoolZero(PagedPool, cHeaps * sizeof(*pvmList), GDITAG_DDRAW);
            if (pvmList != NULL)
                RtlCopyMemory(pvmList, pdd->pvmList, cHeaps * sizeof(*pvmList));
            else
                bSuccess = FALSE;
        }
        if (puFourCC != NULL && cFourCC != 0)
        {
            pdwFourCC = ExAllocatePoolZero(PagedPool, cFourCC * sizeof(*pdwFourCC), GDITAG_DDRAW);
            if (pdwFourCC != NULL)
                RtlCopyMemory(pdwFourCC, pdd->pdwFourCC, cFourCC * sizeof(*pdwFourCC));
            else
                bSuccess = FALSE;
        }
    }
    DDRAW_vUnlock(ppdev);

    if (pvmList != NULL)
    {
        for (i = 0; i < cHeaps; i++)
            pvmList[i].lpHeap = NULL;
    }
    if (bSuccess)
    {
        bSuccess = DDRAW_bReturn(pHalInfo, &HalInfo, sizeof(HalInfo)) &&
                   DDRAW_bReturn(pCallBackFlags, adwFlags, sizeof(adwFlags)) &&
                   DDRAW_bReturn(puNumHeaps, &cHeaps, sizeof(cHeaps)) &&
                   DDRAW_bReturn(puNumFourCC, &cFourCC, sizeof(cFourCC)) &&
                   (puD3dCallbacks == NULL || DDRAW_bReturn(puD3dCallbacks, &Callbacks, sizeof(Callbacks))) &&
                   (puD3dDriverData == NULL || DDRAW_bReturn(puD3dDriverData, &Global, sizeof(Global))) &&
                   (puD3dBufferCallbacks == NULL || DDRAW_bReturn(puD3dBufferCallbacks, &Buffers, sizeof(Buffers))) &&
                   (pFormats == NULL || DDRAW_bReturn(puD3dTextureFormats, pFormats, cjFormats)) &&
                   (pvmList == NULL || DDRAW_bReturn(puvmList, pvmList, cHeaps * sizeof(*pvmList))) &&
                   (pdwFourCC == NULL || DDRAW_bReturn(puFourCC, pdwFourCC, cFourCC * sizeof(*pdwFourCC)));
    }
    if (pFormats != NULL)
        ExFreePoolWithTag(pFormats, GDITAG_DDRAW);
    if (pvmList != NULL)
        ExFreePoolWithTag(pvmList, GDITAG_DDRAW);
    if (pdwFourCC != NULL)
        ExFreePoolWithTag(pdwFourCC, GDITAG_DDRAW);
    return bSuccess;
}

DWORD
APIENTRY
NtGdiDdGetDriverInfo(
    _In_ HANDLE hDirectDraw,
    _Inout_ PDD_GETDRIVERINFODATA puGetDriverInfoData)
{
    union
    {
        DD_MISCELLANEOUSCALLBACKS Misc;
        DD_NTCALLBACKS Nt;
        ULONGLONG aull[D3DOBJ_INFO_SIZE / sizeof(ULONGLONG)];
    } Info;
    DD_GETDRIVERINFODATA Data;
    PPDEVOBJ ppdev;
    PDDLOCALOBJ pLocal;
    PENGDIRECTDRAW pdd;
    DWORD cjActual = 0;

    if (!DDRAW_bCapture(&Data, puGetDriverInfoData, sizeof(Data)))
        return DDHAL_DRIVER_NOTHANDLED;
    RtlZeroMemory(&Info, sizeof(Info));
    if (IsEqualGUID(&Data.guidInfo, &GUID_DDStereoMode) &&
        (Data.dwExpectedSize > sizeof(Info) || !DDRAW_bCapture(&Info, Data.lpvData, Data.dwExpectedSize)))
    {
        Data.dwExpectedSize = 0;
    }

    pLocal = DDRAW_pvLock(hDirectDraw, DdDirectDraw, &ppdev);
    if (pLocal == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    Data.ddRVal = DDERR_CURRENTLYNOTAVAIL;
    if (pLocal->bActive)
    {
        pdd = ppdev->pDirectDraw;
        if (IsEqualGUID(&Data.guidInfo, &GUID_MiscellaneousCallbacks))
        {
            Info.Misc.dwSize = cjActual = sizeof(Info.Misc);
            Info.Misc.dwFlags = DDHAL_MISCCB32_GETAVAILDRIVERMEMORY;
            Data.ddRVal = DD_OK;
        }
        else if (IsEqualGUID(&Data.guidInfo, &GUID_NTCallbacks))
        {
            Info.Nt.dwSize = cjActual = sizeof(Info.Nt);
            Info.Nt.dwFlags = pdd->ddNtCallbacks.dwFlags;
            Data.ddRVal = DD_OK;
        }
        else if (IsEqualGUID(&Data.guidInfo, &GUID_NonLocalVidMemCaps) ||
                 IsEqualGUID(&Data.guidInfo, &GUID_DDMoreCaps) ||
                 IsEqualGUID(&Data.guidInfo, &GUID_DDMoreSurfaceCaps))
        {
            if (DDRAW_bQueryInfo(pdd, &Data.guidInfo, &Info, min(Data.dwExpectedSize, sizeof(Info)), &cjActual))
                Data.ddRVal = DD_OK;
        }
        else if (D3DOBJ_bQueryInfo(pdd, &Data.guidInfo, &Info, Data.dwExpectedSize, &cjActual))
        {
            Data.ddRVal = DD_OK;
        }
    }
    DDRAW_vUnlock(ppdev);

    Data.dwActualSize = cjActual;
    if (Data.ddRVal == DD_OK && !DDRAW_bReturn(Data.lpvData, &Info, min(cjActual, Data.dwExpectedSize)))
        Data.ddRVal = DDERR_INVALIDPARAMS;
    DDRAW_RETURN_FIELD(puGetDriverInfoData, Data, dwActualSize);
    DDRAW_RETURN_FIELD(puGetDriverInfoData, Data, ddRVal);
    return DDHAL_DRIVER_HANDLED;
}

DWORD
APIENTRY
NtGdiDdCanCreateSurface(
    _In_ HANDLE hDirectDraw,
    _Inout_ PDD_CANCREATESURFACEDATA puCanCreateSurfaceData)
{
    DD_CANCREATESURFACEDATA Data;
    DDSURFACEDESC Desc;
    PPDEVOBJ ppdev;
    PDDLOCALOBJ pLocal;
    DWORD dwResult = DDHAL_DRIVER_HANDLED;

    if (!DDRAW_bCapture(&Data, puCanCreateSurfaceData, sizeof(Data)) ||
        !DDRAW_bCapture(&Desc, Data.lpDDSurfaceDesc, sizeof(Desc)))
    {
        return DDHAL_DRIVER_NOTHANDLED;
    }
    Desc.dwSize = sizeof(Desc);
    Desc.dwFlags &= ~DDSD_LPSURFACE;
    Desc.lpSurface = NULL;

    pLocal = DDRAW_pvLock(hDirectDraw, DdDirectDraw, &ppdev);
    if (pLocal == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    if (!pLocal->bActive)
        Data.ddRVal = DDERR_SURFACELOST;
    else
        Data.ddRVal = (Desc.dwFlags & DDSD_CAPS) ? DDSURF_hrCheckCaps(ppdev->pDirectDraw, Desc.ddsCaps.dwCaps) : DD_OK;
    if (Data.ddRVal == DD_OK)
        Data.ddRVal = DDRAW_hrCanCreate(ppdev->pDirectDraw, &Desc, &dwResult);
    DDRAW_vUnlock(ppdev);
    DDRAW_RETURN_FIELD(puCanCreateSurfaceData, Data, ddRVal);
    return dwResult;
}

typedef struct _DDSURFCAPTURE
{
    HANDLE hSurface;
    DD_SURFACE_LOCAL ddLocal;
    DD_SURFACE_MORE ddMore;
    DD_SURFACE_GLOBAL ddGlobal;
    PDDSURFOBJ pSurf;
    BOOLEAN bNew;
} DDSURFCAPTURE, *PDDSURFCAPTURE;

BOOLEAN
DDSURF_bDescribe(
    _Inout_ PDDSURFOBJ pSurf,
    _In_ const DD_SURFACE_LOCAL *pLocal,
    _In_ const DD_SURFACE_MORE *pMore,
    _In_ const DD_SURFACE_GLOBAL *pGlobal)
{
    pSurf->ddLocal.dwFlags = pLocal->dwFlags & (DDRAWISURF_HASCKEYSRCBLT | DDRAWISURF_HASPIXELFORMAT |
                                                DDRAWISURF_HASOVERLAYDATA | DDRAWISURF_FRONTBUFFER |
                                                DDRAWISURF_BACKBUFFER);
    pSurf->ddLocal.ddsCaps = pLocal->ddsCaps;
    pSurf->ddLocal.ddckCKSrcBlt = pLocal->ddckCKSrcBlt;
    pSurf->ddLocal.ddckCKDestBlt = pLocal->ddckCKDestBlt;
    pSurf->ddMore.dwMipMapCount = pMore->dwMipMapCount;
    pSurf->ddMore.ddsCapsEx = pMore->ddsCapsEx;
    pSurf->ddGlobal.wWidth = pGlobal->wWidth;
    pSurf->ddGlobal.wHeight = pGlobal->wHeight;
    pSurf->ddGlobal.lPitch = pGlobal->lPitch;
    pSurf->ddGlobal.ddpfSurface = pGlobal->ddpfSurface;
    return DDSURF_bSetHandle(pSurf, pMore->dwSurfaceHandle);
}

DWORD
APIENTRY
NtGdiDdCreateSurface(
    _In_ HANDLE hDirectDraw,
    _In_ HANDLE *hSurface,
    _Inout_ DDSURFACEDESC *puSurfaceDescription,
    _Inout_ DD_SURFACE_GLOBAL *puSurfaceGlobalData,
    _Inout_ DD_SURFACE_LOCAL *puSurfaceLocalData,
    _Inout_ DD_SURFACE_MORE *puSurfaceMoreData,
    _Inout_ DD_CREATESURFACEDATA *puCreateSurfaceData,
    _Out_ HANDLE *puhSurface)
{
    DD_CREATESURFACEDATA Data;
    DDSURFACEDESC Desc, DescDriver;
    PDDSURFCAPTURE pCapture;
    PDDSURFOBJ pSurf, apSurf[DDSURF_MAX_CHAIN];
    PDDLOCALOBJ pLocal;
    PPDEVOBJ ppdev;
    HRESULT hr = DD_OK;
    BOOLEAN bChain;
    DWORD i, iOther;

    if (!DDRAW_bCapture(&Data, puCreateSurfaceData, sizeof(Data)) ||
        !DDRAW_bCapture(&Desc, puSurfaceDescription, sizeof(Desc)) ||
        Data.dwSCnt == 0 || Data.dwSCnt > DDSURF_MAX_CHAIN)
    {
        return DDHAL_DRIVER_NOTHANDLED;
    }
    pCapture = ExAllocatePoolZero(PagedPool, Data.dwSCnt * sizeof(*pCapture), GDITAG_DDRAW);
    if (pCapture == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    for (i = 0; i < Data.dwSCnt; i++)
    {
        if (!DDRAW_bCapture(&pCapture[i].hSurface, &hSurface[i], sizeof(HANDLE)) ||
            !DDRAW_bCapture(&pCapture[i].ddGlobal, &puSurfaceGlobalData[i], sizeof(DD_SURFACE_GLOBAL)) ||
            !DDRAW_bCapture(&pCapture[i].ddLocal, &puSurfaceLocalData[i], sizeof(DD_SURFACE_LOCAL)) ||
            !DDRAW_bCapture(&pCapture[i].ddMore, &puSurfaceMoreData[i], sizeof(DD_SURFACE_MORE)))
        {
            ExFreePoolWithTag(pCapture, GDITAG_DDRAW);
            return DDHAL_DRIVER_NOTHANDLED;
        }
    }

    bChain = Data.dwSCnt > 1 && (pCapture[0].ddLocal.ddsCaps.dwCaps & DDSCAPS_TEXTURE);

    pLocal = DDRAW_pvLock(hDirectDraw, DdDirectDraw, &ppdev);
    if (pLocal == NULL)
    {
        ExFreePoolWithTag(pCapture, GDITAG_DDRAW);
        return DDHAL_DRIVER_NOTHANDLED;
    }
    if (!pLocal->bActive)
        hr = DDERR_SURFACELOST;
    for (i = 0; i < Data.dwSCnt && hr == DD_OK; i++)
    {
        pSurf = DDSURF_pSibling(pCapture[i].hSurface, pLocal);
        if (pSurf == NULL)
        {
            pSurf = DDSURF_pCreate(pLocal);
            pCapture[i].bNew = TRUE;
        }
        for (iOther = 0; iOther < i && apSurf[iOther] != pSurf; iOther++)
            ;
        if (pSurf != NULL && (iOther != i || pSurf->Memory != DdMemoryNone))
        {
            hr = DDERR_INVALIDPARAMS;
            break;
        }
        if (pSurf == NULL)
        {
            hr = DDERR_OUTOFMEMORY;
            break;
        }
        pCapture[i].pSurf = pSurf;
        DDSURF_vFreeUserMemory(pSurf);
        if (!DDSURF_bDescribe(pSurf, &pCapture[i].ddLocal, &pCapture[i].ddMore, &pCapture[i].ddGlobal))
        {
            hr = DDERR_INVALIDPARAMS;
            break;
        }
        pSurf->bLost = FALSE;
        apSurf[i] = pSurf;
        if (!bChain)
        {
            DescDriver = Desc;
            hr = DDSURF_hrPlace(ppdev->pDirectDraw, &pSurf, 1, &DescDriver);
        }
    }
    if (bChain && hr == DD_OK)
        hr = DDSURF_hrPlace(ppdev->pDirectDraw, apSurf, Data.dwSCnt, &Desc);
    if (hr != DD_OK)
    {
        for (i = 0; i < Data.dwSCnt; i++)
        {
            pSurf = pCapture[i].pSurf;
            if (pSurf == NULL)
                continue;
            if (pCapture[i].bNew)
            {
                DDSURF_vDelete(ppdev, pSurf);
            }
            else
            {
                DDSURF_vReleaseMemory(ppdev, pSurf);
                pSurf->bLost = TRUE;
            }
        }
    }
    else
    {
        for (i = 0; i < Data.dwSCnt; i++)
        {
            pSurf = pCapture[i].pSurf;
            pCapture[i].hSurface = pSurf->Object.hObject;
            pCapture[i].ddLocal.ddsCaps = pSurf->ddLocal.ddsCaps;
            pCapture[i].ddMore.ddsCapsEx = pSurf->ddMore.ddsCapsEx;
            pCapture[i].ddGlobal = pSurf->ddGlobal;
            pCapture[i].ddGlobal.dwReserved1 = 0;
            pCapture[i].ddGlobal.hCreatorProcess = NULL;
            if (pSurf->Memory == DdMemoryHeap)
                pCapture[i].ddGlobal.lpVidMemHeap = NULL;
        }
    }
    DDRAW_vUnlock(ppdev);

    for (i = 0; i < Data.dwSCnt && hr == DD_OK; i++)
    {
        if (!DDRAW_bReturn(&puSurfaceGlobalData[i], &pCapture[i].ddGlobal, sizeof(DD_SURFACE_GLOBAL)) ||
            !DDRAW_bReturn(&puSurfaceLocalData[i].ddsCaps, &pCapture[i].ddLocal.ddsCaps, sizeof(DDSCAPS)) ||
            !DDRAW_bReturn(&puSurfaceMoreData[i].ddsCapsEx, &pCapture[i].ddMore.ddsCapsEx, sizeof(DDSCAPSEX)) ||
            !DDRAW_bReturn(&puhSurface[i], &pCapture[i].hSurface, sizeof(HANDLE)))
        {
            hr = DDERR_INVALIDPARAMS;
        }
    }
    ExFreePoolWithTag(pCapture, GDITAG_DDRAW);
    Data.ddRVal = hr;
    DDRAW_RETURN_FIELD(puCreateSurfaceData, Data, ddRVal);
    return DDHAL_DRIVER_HANDLED;
}

/* Registers a surface the driver does not know; only surfaces from NtGdiDdCreateSurface reach the driver */
HANDLE
APIENTRY
NtGdiDdCreateSurfaceObject(
    _In_ HANDLE hDirectDrawLocal,
    _In_ HANDLE hSurface,
    _In_ PDD_SURFACE_LOCAL puSurfaceLocal,
    _In_ PDD_SURFACE_MORE puSurfaceMore,
    _In_ PDD_SURFACE_GLOBAL puSurfaceGlobal,
    _In_ BOOL bComplete)
{
    DD_SURFACE_LOCAL ddLocal;
    DD_SURFACE_MORE ddMore;
    DD_SURFACE_GLOBAL ddGlobal;
    PDDLOCALOBJ pLocal;
    PDDSURFOBJ pSurf;
    PPDEVOBJ ppdev;
    HANDLE hResult = NULL;
    BOOLEAN bNew;

    if (!DDRAW_bCapture(&ddLocal, puSurfaceLocal, sizeof(ddLocal)) ||
        !DDRAW_bCapture(&ddMore, puSurfaceMore, sizeof(ddMore)) ||
        !DDRAW_bCapture(&ddGlobal, puSurfaceGlobal, sizeof(ddGlobal)))
    {
        return NULL;
    }
    pLocal = DDRAW_pvLock(hDirectDrawLocal, DdDirectDraw, &ppdev);
    if (pLocal == NULL)
        return NULL;
    pSurf = DDSURF_pSibling(hSurface, pLocal);
    bNew = pSurf == NULL;
    if (bNew)
        pSurf = DDSURF_pCreate(pLocal);
    if (pSurf != NULL)
    {
        if (pSurf->Memory != DdMemoryNone || DDSURF_bDescribe(pSurf, &ddLocal, &ddMore, &ddGlobal))
            hResult = pSurf->Object.hObject;
        else if (bNew)
            DDSURF_vDelete(ppdev, pSurf);
    }
    DDRAW_vUnlock(ppdev);
    return hResult;
}

BOOL
APIENTRY
NtGdiDdDeleteSurfaceObject(
    _In_ HANDLE hSurface)
{
    PPDEVOBJ ppdev;
    PDDSURFOBJ pSurf = DDRAW_pvLock(hSurface, DdSurface, &ppdev);

    if (pSurf == NULL)
        return FALSE;
    DDSURF_vDelete(ppdev, pSurf);
    DDRAW_vUnlock(ppdev);
    return TRUE;
}

DWORD
APIENTRY
NtGdiDdDestroySurface(
    _In_ HANDLE hSurface,
    _In_ BOOL bRealDestroy)
{
    PPDEVOBJ ppdev;
    PDDSURFOBJ pSurf = DDRAW_pvLock(hSurface, DdSurface, &ppdev);

    if (pSurf == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    DDSURF_vReleaseMemory(ppdev, pSurf);
    pSurf->bLost = TRUE;
    if (bRealDestroy)
        DDSURF_vFreeUserMemory(pSurf);
    DDRAW_vUnlock(ppdev);
    return DDHAL_DRIVER_HANDLED;
}

static
BOOLEAN
DDSURF_bContains(
    _In_ PDDSURFOBJ pSurf,
    _In_ const RECTL *prcl)
{
    return prcl->left >= 0 && prcl->top >= 0 && prcl->left < prcl->right && prcl->top < prcl->bottom &&
           (ULONG)prcl->right <= pSurf->ddGlobal.wWidth && (ULONG)prcl->bottom <= pSurf->ddGlobal.wHeight;
}

DWORD
APIENTRY
NtGdiDdBlt(
    _In_ HANDLE hSurfaceDest,
    _In_ HANDLE hSurfaceSrc,
    _Inout_ PDD_BLTDATA puBltData)
{
    DD_BLTDATA Data;
    PPDEVOBJ ppdev;
    PDDSURFOBJ pDest, pSrc = NULL;
    PENGDIRECTDRAW pdd;
    DWORD dwResult = DDHAL_DRIVER_NOTHANDLED;
    HRESULT hr = DDERR_UNSUPPORTED;
    BOOLEAN bNeedsSource, bExclude;

    if (!DDRAW_bCapture(&Data, puBltData, sizeof(Data)) || (Data.dwFlags & ~DDBLT_ALLOWED))
        return DDHAL_DRIVER_NOTHANDLED;
    bNeedsSource = !(Data.dwFlags & (DDBLT_COLORFILL | DDBLT_DEPTHFILL));

    pDest = DDRAW_pvLock(hSurfaceDest, DdSurface, &ppdev);
    if (pDest == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    pdd = ppdev->pDirectDraw;
    if (bNeedsSource)
        pSrc = DDSURF_pSibling(hSurfaceSrc, pDest->Object.pLocal);

    if (pDest->bLost || (pSrc != NULL && pSrc->bLost))
    {
        hr = DDERR_SURFACELOST;
        dwResult = DDHAL_DRIVER_HANDLED;
    }
    else if (DDSURF_bDrawable(pDest) && (!bNeedsSource || (pSrc != NULL && DDSURF_bSource(pdd, pSrc))) &&
             DDRAW_HOOKED(pdd->ddSurfaceCallbacks, DDHAL_SURFCB32_BLT, Blt))
    {
        if (!DDSURF_bContains(pDest, &Data.rDest) || (pSrc != NULL && !DDSURF_bContains(pSrc, &Data.rSrc)))
        {
            hr = DDERR_INVALIDRECT;
            dwResult = DDHAL_DRIVER_HANDLED;
        }
        else
        {
            Data.lpDD = &pdd->ddGlobal;
            Data.lpDDDestSurface = &pDest->ddLocal;
            Data.lpDDSrcSurface = pSrc != NULL ? &pSrc->ddLocal : NULL;
            Data.dwROPFlags = 0;
            Data.Blt = NULL;
            Data.IsClipped = FALSE;
            Data.dwRectCnt = 0;
            Data.prDestRects = NULL;
            Data.dwAFlags = 0;
            Data.ddRVal = DDERR_GENERIC;
            Data.bltFX.dwSize = sizeof(Data.bltFX);
            Data.bltFX.dwDDFX &= ~(DDBLTFX_NOTEARING | DDBLTFX_ZBUFFERRANGE | DDBLTFX_ZBUFFERBASEDEST);
            Data.bltFX.lpDDSZBufferDest = NULL;
            Data.bltFX.lpDDSZBufferSrc = NULL;
            Data.bltFX.lpDDSAlphaDest = NULL;
            Data.bltFX.lpDDSAlphaSrc = NULL;
            if (bNeedsSource)
                Data.bltFX.lpDDSPattern = NULL;
            if ((Data.dwFlags & DDBLT_KEYSRC) && pSrc != NULL)
            {
                Data.dwFlags = (Data.dwFlags & ~DDBLT_KEYSRC) | DDBLT_KEYSRCOVERRIDE;
                Data.bltFX.ddckSrcColorkey = pSrc->ddLocal.ddckCKSrcBlt;
            }
            if (Data.dwFlags & DDBLT_KEYDEST)
            {
                Data.dwFlags = (Data.dwFlags & ~DDBLT_KEYDEST) | DDBLT_KEYDESTOVERRIDE;
                Data.bltFX.ddckDestColorkey = pDest->ddLocal.ddckCKDestBlt;
            }
            bExclude = DDSURF_bOnScreen(pdd, pDest) && !pDest->bPointerExcluded;
            if (bExclude)
                DDSURF_vExcludePointer(ppdev, pDest, &Data.rDest);
            dwResult = pdd->ddSurfaceCallbacks.Blt(&Data);
            if (bExclude)
                DDSURF_vIncludePointer(ppdev, pDest, TRUE);
            hr = Data.ddRVal;
        }
    }
    DDRAW_vUnlock(ppdev);

    if (dwResult == DDHAL_DRIVER_HANDLED)
        DDRAW_bReturn(&puBltData->ddRVal, &hr, sizeof(hr));
    return dwResult;
}

DWORD
APIENTRY
NtGdiDdFlip(
    _In_ HANDLE hSurfaceCurrent,
    _In_ HANDLE hSurfaceTarget,
    _In_ HANDLE hSurfaceCurrentLeft,
    _In_ HANDLE hSurfaceTargetLeft,
    _Inout_ PDD_FLIPDATA puFlipData)
{
    DD_FLIPDATA Data;
    PPDEVOBJ ppdev;
    PDDSURFOBJ pCurrent, pTarget;
    DWORD dwResult = DDHAL_DRIVER_NOTHANDLED;
    HRESULT hr = DDERR_UNSUPPORTED;

    if (!DDRAW_bCapture(&Data, puFlipData, sizeof(Data)) || (Data.dwFlags & DDFLIP_STEREO))
        return DDHAL_DRIVER_NOTHANDLED;

    pCurrent = DDRAW_pvLock(hSurfaceCurrent, DdSurface, &ppdev);
    if (pCurrent == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    pTarget = DDSURF_pSibling(hSurfaceTarget, pCurrent->Object.pLocal);
    if (pTarget != NULL)
    {
        if (pCurrent->bLost || pTarget->bLost)
        {
            hr = DDERR_SURFACELOST;
            dwResult = DDHAL_DRIVER_HANDLED;
        }
        else if (pCurrent != pTarget && DDSURF_bDrawable(pCurrent) && DDSURF_bDrawable(pTarget))
        {
            if (pCurrent->ddGlobal.wWidth != pTarget->ddGlobal.wWidth ||
                pCurrent->ddGlobal.wHeight != pTarget->ddGlobal.wHeight ||
                !DDRAW_bSamePixelFormat(&pCurrent->ddGlobal.ddpfSurface, &pTarget->ddGlobal.ddpfSurface))
            {
                hr = DDERR_INVALIDPARAMS;
                dwResult = DDHAL_DRIVER_HANDLED;
            }
            else
            {
                dwResult = DDSURF_dwFlip(ppdev->pDirectDraw, pCurrent, pTarget, Data.dwFlags, &hr);
            }
        }
    }
    DDRAW_vUnlock(ppdev);
    if (dwResult == DDHAL_DRIVER_HANDLED)
        DDRAW_bReturn(&puFlipData->ddRVal, &hr, sizeof(hr));
    return dwResult;
}

DWORD
APIENTRY
NtGdiDdLock(
    _In_ HANDLE hSurface,
    _Inout_ PDD_LOCKDATA puLockData,
    _In_ HDC hdcClip)
{
    DD_LOCKDATA Data;
    PPDEVOBJ ppdev;
    PDDSURFOBJ pSurf;
    PENGDIRECTDRAW pdd;
    RECTL rclLock;
    FLATPTR fpSurface;
    PDD_SURFCB_LOCK pfnLock = NULL;
    DWORD dwResult = DDHAL_DRIVER_NOTHANDLED;
    HRESULT hr = DDERR_GENERIC;

    if (!DDRAW_bCapture(&Data, puLockData, sizeof(Data)))
        return DDHAL_DRIVER_NOTHANDLED;

    pSurf = DDRAW_pvLock(hSurface, DdSurface, &ppdev);
    if (pSurf == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    pdd = ppdev->pDirectDraw;
    Data.lpSurfData = NULL;
    if (pSurf->bLost)
    {
        hr = DDERR_SURFACELOST;
    }
    else if (!DDSURF_bUsable(pSurf))
    {
        hr = DDERR_UNSUPPORTED;
    }
    else if (Data.bHasRect && !DDSURF_bBuffer(pSurf) && !DDSURF_bContains(pSurf, &Data.rArea))
    {
        hr = DDERR_INVALIDRECT;
    }
    else if (Data.bHasRect && DDSURF_bSystem(pSurf) && (pSurf->ddGlobal.ddpfSurface.dwFlags & DDPF_FOURCC))
    {
        hr = DDERR_UNSUPPORTED;
    }
    else if (DDSURF_bSystem(pSurf))
    {
        Data.lpSurfData = (PVOID)pSurf->ddGlobal.fpVidMem;
        if (Data.bHasRect && !DDSURF_bBuffer(pSurf))
        {
            Data.lpSurfData = (PVOID)(pSurf->ddGlobal.fpVidMem + (LONG_PTR)Data.rArea.top * pSurf->ddGlobal.lPitch +
                                      (FLATPTR)(ULONG)Data.rArea.left * pSurf->ddGlobal.ddpfSurface.dwRGBBitCount / 8);
        }
        pSurf->cLocks++;
        ASSERT(pSurf->cLocks != 0);
        hr = DD_OK;
    }
    else if (!DDRAW_bMapMemory(pdd, pSurf->Object.pLocal) && pSurf->Memory != DdMemoryUser && !pSurf->bAgpView)
    {
        hr = DDERR_GENERIC;
    }
    else
    {
        rclLock.left = 0;
        rclLock.top = 0;
        rclLock.right = (LONG)pSurf->ddGlobal.wWidth;
        rclLock.bottom = (LONG)pSurf->ddGlobal.wHeight;
        if (Data.bHasRect && !DDSURF_bBuffer(pSurf))
            rclLock = Data.rArea;

        if (!DDSURF_bBuffer(pSurf) && DDRAW_HOOKED(pdd->ddSurfaceCallbacks, DDHAL_SURFCB32_LOCK, Lock))
            pfnLock = pdd->ddSurfaceCallbacks.Lock;
        if (DDSURF_bBuffer(pSurf) && DDRAW_HOOKED(pdd->ddBufferCallbacks, DDHAL_EXEBUFCB32_LOCKEXEBUF, LockD3DBuffer))
            pfnLock = pdd->ddBufferCallbacks.LockD3DBuffer;
        if (pfnLock != NULL)
        {
            Data.lpDD = &pdd->ddGlobal;
            Data.lpDDSurface = &pSurf->ddLocal;
            Data.Lock = NULL;
            Data.fpProcess = pSurf->Object.pLocal->fpProcess;
            Data.ddRVal = DD_OK;
            dwResult = pfnLock(&Data);
            hr = Data.ddRVal;
        }
        if (dwResult != DDHAL_DRIVER_HANDLED)
        {
            fpSurface = pSurf->ddGlobal.fpVidMem;
            if (pSurf->Memory != DdMemoryUser && !pSurf->bAgpView)
                fpSurface += pSurf->Object.pLocal->fpProcess;
            fpSurface += (LONG_PTR)rclLock.top * pSurf->ddGlobal.lPitch;
            fpSurface += (FLATPTR)(ULONG)rclLock.left * pSurf->ddGlobal.ddpfSurface.dwRGBBitCount / 8;
            Data.lpSurfData = (PVOID)fpSurface;
            hr = DD_OK;
        }
        if (hr == DD_OK)
        {
            pSurf->cLocks++;
            ASSERT(pSurf->cLocks != 0);
            if (DDSURF_bOnScreen(pdd, pSurf))
                DDSURF_vExcludePointer(ppdev, pSurf, &rclLock);
        }
    }
    DDRAW_vUnlock(ppdev);

    Data.ddRVal = hr;
    DDRAW_RETURN_FIELD(puLockData, Data, lpSurfData);
    DDRAW_RETURN_FIELD(puLockData, Data, ddRVal);
    return DDHAL_DRIVER_HANDLED;
}

DWORD
APIENTRY
NtGdiDdUnlock(
    _In_ HANDLE hSurface,
    _Inout_ PDD_UNLOCKDATA puUnlockData)
{
    PPDEVOBJ ppdev;
    PDDSURFOBJ pSurf = DDRAW_pvLock(hSurface, DdSurface, &ppdev);
    HRESULT hr;

    if (pSurf == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    if (pSurf->cLocks != 0)
    {
        DDSURF_vUnlockDriver(ppdev->pDirectDraw, pSurf, &hr);
        if (--pSurf->cLocks == 0)
            DDSURF_vIncludePointer(ppdev, pSurf, TRUE);
    }
    else if (pSurf->cStaleLocks != 0)
    {
        ASSERT(pSurf->Object.pLocal->cStaleLocks != 0);
        pSurf->cStaleLocks--;
        pSurf->Object.pLocal->cStaleLocks--;
        hr = DDERR_SURFACELOST;
    }
    else
    {
        hr = DDERR_NOTLOCKED;
    }
    DDRAW_vUnlock(ppdev);
    DDRAW_bReturn(&puUnlockData->ddRVal, &hr, sizeof(hr));
    return DDHAL_DRIVER_HANDLED;
}

DWORD
APIENTRY
NtGdiDdGetBltStatus(
    _In_ HANDLE hSurface,
    _Inout_ PDD_GETBLTSTATUSDATA puGetBltStatusData)
{
    DD_GETBLTSTATUSDATA Data;
    PPDEVOBJ ppdev;
    PDDSURFOBJ pSurf;
    PENGDIRECTDRAW pdd;
    DWORD dwResult = DDHAL_DRIVER_NOTHANDLED;

    if (!DDRAW_bCapture(&Data, puGetBltStatusData, sizeof(Data)))
        return DDHAL_DRIVER_NOTHANDLED;
    pSurf = DDRAW_pvLock(hSurface, DdSurface, &ppdev);
    if (pSurf == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    pdd = ppdev->pDirectDraw;
    if (pSurf->bLost)
    {
        Data.ddRVal = DDERR_SURFACELOST;
        dwResult = DDHAL_DRIVER_HANDLED;
    }
    else if (DDSURF_bDrawable(pSurf) &&
             DDRAW_HOOKED(pdd->ddSurfaceCallbacks, DDHAL_SURFCB32_GETBLTSTATUS, GetBltStatus))
    {
        Data.lpDD = &pdd->ddGlobal;
        Data.lpDDSurface = &pSurf->ddLocal;
        Data.GetBltStatus = NULL;
        dwResult = pdd->ddSurfaceCallbacks.GetBltStatus(&Data);
    }
    DDRAW_vUnlock(ppdev);
    if (dwResult == DDHAL_DRIVER_HANDLED)
        DDRAW_RETURN_FIELD(puGetBltStatusData, Data, ddRVal);
    return dwResult;
}

DWORD
APIENTRY
NtGdiDdGetFlipStatus(
    _In_ HANDLE hSurface,
    _Inout_ PDD_GETFLIPSTATUSDATA puGetFlipStatusData)
{
    DD_GETFLIPSTATUSDATA Data;
    PPDEVOBJ ppdev;
    PDDSURFOBJ pSurf;
    PENGDIRECTDRAW pdd;
    DWORD dwResult = DDHAL_DRIVER_NOTHANDLED;

    if (!DDRAW_bCapture(&Data, puGetFlipStatusData, sizeof(Data)))
        return DDHAL_DRIVER_NOTHANDLED;
    pSurf = DDRAW_pvLock(hSurface, DdSurface, &ppdev);
    if (pSurf == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    pdd = ppdev->pDirectDraw;
    if (pSurf->bLost)
    {
        Data.ddRVal = DDERR_SURFACELOST;
        dwResult = DDHAL_DRIVER_HANDLED;
    }
    else if (DDSURF_bDrawable(pSurf) &&
             DDRAW_HOOKED(pdd->ddSurfaceCallbacks, DDHAL_SURFCB32_GETFLIPSTATUS, GetFlipStatus))
    {
        Data.lpDD = &pdd->ddGlobal;
        Data.lpDDSurface = &pSurf->ddLocal;
        Data.GetFlipStatus = NULL;
        dwResult = pdd->ddSurfaceCallbacks.GetFlipStatus(&Data);
    }
    DDRAW_vUnlock(ppdev);
    if (dwResult == DDHAL_DRIVER_HANDLED)
        DDRAW_RETURN_FIELD(puGetFlipStatusData, Data, ddRVal);
    return dwResult;
}

DWORD
APIENTRY
NtGdiDdSetColorKey(
    _In_ HANDLE hSurface,
    _Inout_ PDD_SETCOLORKEYDATA puSetColorKeyData)
{
    DD_SETCOLORKEYDATA Data;
    PPDEVOBJ ppdev;
    PDDSURFOBJ pSurf;
    PENGDIRECTDRAW pdd;

    if (!DDRAW_bCapture(&Data, puSetColorKeyData, sizeof(Data)))
        return DDHAL_DRIVER_NOTHANDLED;
    pSurf = DDRAW_pvLock(hSurface, DdSurface, &ppdev);
    if (pSurf == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    pdd = ppdev->pDirectDraw;
    if (pSurf->bLost)
    {
        Data.ddRVal = DDERR_SURFACELOST;
    }
    else
    {
        if (Data.dwFlags & (DDCKEY_SRCBLT | DDCKEY_SRCOVERLAY))
        {
            pSurf->ddLocal.ddckCKSrcBlt = Data.ckNew;
            pSurf->ddLocal.dwFlags |= DDRAWISURF_HASCKEYSRCBLT;
        }
        if (Data.dwFlags & (DDCKEY_DESTBLT | DDCKEY_DESTOVERLAY))
            pSurf->ddLocal.ddckCKDestBlt = Data.ckNew;
        Data.ddRVal = DD_OK;
        if (DDSURF_bDrawable(pSurf) &&
            DDRAW_HOOKED(pdd->ddSurfaceCallbacks, DDHAL_SURFCB32_SETCOLORKEY, SetColorKey))
        {
            Data.lpDD = &pdd->ddGlobal;
            Data.lpDDSurface = &pSurf->ddLocal;
            Data.SetColorKey = NULL;
            if (pdd->ddSurfaceCallbacks.SetColorKey(&Data) != DDHAL_DRIVER_HANDLED)
                Data.ddRVal = DD_OK;
        }
    }
    DDRAW_vUnlock(ppdev);
    DDRAW_RETURN_FIELD(puSetColorKeyData, Data, ddRVal);
    return DDHAL_DRIVER_HANDLED;
}

BOOL
APIENTRY
NtGdiDdAttachSurface(
    _In_ HANDLE hSurfaceFrom,
    _In_ HANDLE hSurfaceTo)
{
    PPDEVOBJ ppdev;
    PDDSURFOBJ pFrom = DDRAW_pvLock(hSurfaceFrom, DdSurface, &ppdev), pTo;
    BOOL bSuccess = FALSE;

    if (pFrom == NULL)
        return FALSE;
    pTo = DDSURF_pSibling(hSurfaceTo, pFrom->Object.pLocal);
    if (pTo != NULL && pTo != pFrom)
        bSuccess = DDSURF_bAttach(pFrom, pTo);
    DDRAW_vUnlock(ppdev);
    return bSuccess;
}

NTSTATUS
APIENTRY
NtGdiDdUnattachSurface(
    _In_ HANDLE hSurface,
    _In_ HANDLE hSurfaceAttached)
{
    PPDEVOBJ ppdev;
    PDDSURFOBJ pFrom = DDRAW_pvLock(hSurface, DdSurface, &ppdev), pTo;

    if (pFrom == NULL)
        return STATUS_INVALID_HANDLE;
    pTo = DDSURF_pSibling(hSurfaceAttached, pFrom->Object.pLocal);
    if (pTo != NULL)
        DDSURF_vDetach(pFrom, pTo);
    DDRAW_vUnlock(ppdev);
    return pTo != NULL ? STATUS_SUCCESS : STATUS_INVALID_HANDLE;
}

DWORD
APIENTRY
NtGdiDdAddAttachedSurface(
    _In_ HANDLE hSurface,
    _In_ HANDLE hSurfaceAttached,
    _Inout_ PDD_ADDATTACHEDSURFACEDATA puAddAttachedSurfaceData)
{
    DD_ADDATTACHEDSURFACEDATA Data;
    PPDEVOBJ ppdev;
    PDDSURFOBJ pFrom = DDRAW_pvLock(hSurface, DdSurface, &ppdev), pTo;
    PENGDIRECTDRAW pdd;
    DWORD dwResult = DDHAL_DRIVER_NOTHANDLED;

    if (pFrom == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    pdd = ppdev->pDirectDraw;
    pTo = DDSURF_pSibling(hSurfaceAttached, pFrom->Object.pLocal);
    RtlZeroMemory(&Data, sizeof(Data));
    if (pTo != NULL && pTo != pFrom)
    {
        if (pFrom->bLost || pTo->bLost)
        {
            Data.ddRVal = DDERR_SURFACELOST;
            dwResult = DDHAL_DRIVER_HANDLED;
        }
        else if (DDSURF_bDrawable(pFrom) && DDSURF_bDrawable(pTo) &&
                 DDRAW_HOOKED(pdd->ddSurfaceCallbacks, DDHAL_SURFCB32_ADDATTACHEDSURFACE, AddAttachedSurface))
        {
            Data.lpDD = &pdd->ddGlobal;
            Data.lpDDSurface = &pFrom->ddLocal;
            Data.lpSurfAttached = &pTo->ddLocal;
            dwResult = pdd->ddSurfaceCallbacks.AddAttachedSurface(&Data);
        }
    }
    DDRAW_vUnlock(ppdev);
    if (dwResult == DDHAL_DRIVER_HANDLED)
        DDRAW_RETURN_FIELD(puAddAttachedSurfaceData, Data, ddRVal);
    return dwResult;
}

DWORD
APIENTRY
NtGdiDdUpdateOverlay(
    _In_ HANDLE hSurfaceDestination,
    _In_ HANDLE hSurfaceSource,
    _Inout_ PDD_UPDATEOVERLAYDATA puUpdateOverlayData)
{
    DD_UPDATEOVERLAYDATA Data;
    PPDEVOBJ ppdev;
    PDDSURFOBJ pSrc, pDest = NULL;
    PENGDIRECTDRAW pdd;
    DWORD dwResult = DDHAL_DRIVER_NOTHANDLED;

    if (!DDRAW_bCapture(&Data, puUpdateOverlayData, sizeof(Data)))
        return DDHAL_DRIVER_NOTHANDLED;
    pSrc = DDRAW_pvLock(hSurfaceSource, DdSurface, &ppdev);
    if (pSrc == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    pdd = ppdev->pDirectDraw;
    if (!(Data.dwFlags & DDOVER_HIDE))
        pDest = DDSURF_pSibling(hSurfaceDestination, pSrc->Object.pLocal);
    if (pSrc->bLost || (pDest != NULL && pDest->bLost))
    {
        Data.ddRVal = DDERR_SURFACELOST;
        dwResult = DDHAL_DRIVER_HANDLED;
    }
    else if (DDSURF_bDrawable(pSrc) && (pSrc->ddLocal.ddsCaps.dwCaps & DDSCAPS_OVERLAY) &&
             ((Data.dwFlags & DDOVER_HIDE) || (pDest != NULL && DDSURF_bDrawable(pDest))) &&
             DDRAW_HOOKED(pdd->ddSurfaceCallbacks, DDHAL_SURFCB32_UPDATEOVERLAY, UpdateOverlay))
    {
        if (!(Data.dwFlags & DDOVER_HIDE) &&
            (!DDSURF_bContains(pDest, &Data.rDest) || !DDSURF_bContains(pSrc, &Data.rSrc)))
        {
            Data.ddRVal = DDERR_INVALIDRECT;
            dwResult = DDHAL_DRIVER_HANDLED;
        }
        else
        {
            Data.lpDD = &pdd->ddGlobal;
            Data.lpDDDestSurface = pDest != NULL ? &pDest->ddLocal : NULL;
            Data.lpDDSrcSurface = &pSrc->ddLocal;
            Data.UpdateOverlay = NULL;
            Data.overlayFX.lpDDSAlphaDest = NULL;
            Data.overlayFX.lpDDSAlphaSrc = NULL;
            dwResult = pdd->ddSurfaceCallbacks.UpdateOverlay(&Data);
            if (dwResult == DDHAL_DRIVER_HANDLED && Data.ddRVal == DD_OK)
                pSrc->ddMore.dwOverlayFlags = Data.dwFlags;
        }
    }
    DDRAW_vUnlock(ppdev);
    if (dwResult == DDHAL_DRIVER_HANDLED)
        DDRAW_RETURN_FIELD(puUpdateOverlayData, Data, ddRVal);
    return dwResult;
}

DWORD
APIENTRY
NtGdiDdSetOverlayPosition(
    _In_ HANDLE hSurfaceSource,
    _In_ HANDLE hSurfaceDestination,
    _Inout_ PDD_SETOVERLAYPOSITIONDATA puSetOverlayPositionData)
{
    DD_SETOVERLAYPOSITIONDATA Data;
    PPDEVOBJ ppdev;
    PDDSURFOBJ pSrc, pDest;
    PENGDIRECTDRAW pdd;
    DWORD dwResult = DDHAL_DRIVER_NOTHANDLED;

    if (!DDRAW_bCapture(&Data, puSetOverlayPositionData, sizeof(Data)))
        return DDHAL_DRIVER_NOTHANDLED;
    pSrc = DDRAW_pvLock(hSurfaceSource, DdSurface, &ppdev);
    if (pSrc == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    pdd = ppdev->pDirectDraw;
    pDest = DDSURF_pSibling(hSurfaceDestination, pSrc->Object.pLocal);
    if (pSrc->bLost || (pDest != NULL && pDest->bLost))
    {
        Data.ddRVal = DDERR_SURFACELOST;
        dwResult = DDHAL_DRIVER_HANDLED;
    }
    else if (pDest != NULL && DDSURF_bDrawable(pDest) && DDSURF_bDrawable(pSrc) &&
             (pSrc->ddLocal.ddsCaps.dwCaps & DDSCAPS_OVERLAY) &&
             DDRAW_HOOKED(pdd->ddSurfaceCallbacks, DDHAL_SURFCB32_SETOVERLAYPOSITION, SetOverlayPosition))
    {
        Data.lpDD = &pdd->ddGlobal;
        Data.lpDDSrcSurface = &pSrc->ddLocal;
        Data.lpDDDestSurface = &pDest->ddLocal;
        Data.SetOverlayPosition = NULL;
        dwResult = pdd->ddSurfaceCallbacks.SetOverlayPosition(&Data);
    }
    DDRAW_vUnlock(ppdev);
    if (dwResult == DDHAL_DRIVER_HANDLED)
        DDRAW_RETURN_FIELD(puSetOverlayPositionData, Data, ddRVal);
    return dwResult;
}

DWORD
APIENTRY
NtGdiDdWaitForVerticalBlank(
    _In_ HANDLE hDirectDraw,
    _Inout_ PDD_WAITFORVERTICALBLANKDATA puWaitForVerticalBlankData)
{
    DD_WAITFORVERTICALBLANKDATA Data;
    PPDEVOBJ ppdev;
    PDDLOCALOBJ pLocal;
    PENGDIRECTDRAW pdd;
    DWORD dwResult = DDHAL_DRIVER_NOTHANDLED;

    if (!DDRAW_bCapture(&Data, puWaitForVerticalBlankData, sizeof(Data)) ||
        (Data.dwFlags != DDWAITVB_I_TESTVB && Data.dwFlags != DDWAITVB_BLOCKBEGIN && Data.dwFlags != DDWAITVB_BLOCKEND))
    {
        return DDHAL_DRIVER_NOTHANDLED;
    }
    pLocal = DDRAW_pvLock(hDirectDraw, DdDirectDraw, &ppdev);
    if (pLocal == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    pdd = ppdev->pDirectDraw;
    if (pLocal->bActive &&
        DDRAW_HOOKED(pdd->ddCallbacks, DDHAL_CB32_WAITFORVERTICALBLANK, WaitForVerticalBlank))
    {
        Data.lpDD = &pdd->ddGlobal;
        Data.bIsInVB = FALSE;
        Data.hEvent = 0;
        Data.WaitForVerticalBlank = NULL;
        dwResult = pdd->ddCallbacks.WaitForVerticalBlank(&Data);
    }
    DDRAW_vUnlock(ppdev);
    if (dwResult == DDHAL_DRIVER_HANDLED)
    {
        DDRAW_RETURN_FIELD(puWaitForVerticalBlankData, Data, bIsInVB);
        DDRAW_RETURN_FIELD(puWaitForVerticalBlankData, Data, ddRVal);
    }
    return dwResult;
}

DWORD
APIENTRY
NtGdiDdGetScanLine(
    _In_ HANDLE hDirectDraw,
    _Inout_ PDD_GETSCANLINEDATA puGetScanLineData)
{
    DD_GETSCANLINEDATA Data;
    PPDEVOBJ ppdev;
    PDDLOCALOBJ pLocal = DDRAW_pvLock(hDirectDraw, DdDirectDraw, &ppdev);
    PENGDIRECTDRAW pdd;
    DWORD dwResult = DDHAL_DRIVER_NOTHANDLED;

    if (pLocal == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    pdd = ppdev->pDirectDraw;
    RtlZeroMemory(&Data, sizeof(Data));
    if (pLocal->bActive && DDRAW_HOOKED(pdd->ddCallbacks, DDHAL_CB32_GETSCANLINE, GetScanLine))
    {
        Data.lpDD = &pdd->ddGlobal;
        dwResult = pdd->ddCallbacks.GetScanLine(&Data);
    }
    DDRAW_vUnlock(ppdev);
    if (dwResult == DDHAL_DRIVER_HANDLED)
    {
        DDRAW_RETURN_FIELD(puGetScanLineData, Data, dwScanLine);
        DDRAW_RETURN_FIELD(puGetScanLineData, Data, ddRVal);
    }
    return dwResult;
}

DWORD
APIENTRY
NtGdiDdGetAvailDriverMemory(
    _In_ HANDLE hDirectDraw,
    _Inout_ PDD_GETAVAILDRIVERMEMORYDATA puGetAvailDriverMemoryData)
{
    DD_GETAVAILDRIVERMEMORYDATA Data;
    PPDEVOBJ ppdev;
    PDDLOCALOBJ pLocal;
    PENGDIRECTDRAW pdd;
    PVIDEOMEMORY pvm;
    DWORD dwCaps, dwKind, cjTotal = 0, cjFree = 0, cjHeapTotal, cjHeapFree, i;

    if (!DDRAW_bCapture(&Data, puGetAvailDriverMemoryData, sizeof(Data)))
        return DDHAL_DRIVER_NOTHANDLED;
    pLocal = DDRAW_pvLock(hDirectDraw, DdDirectDraw, &ppdev);
    if (pLocal == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    if (pLocal->bActive)
    {
        pdd = ppdev->pDirectDraw;
        dwCaps = Data.DDSCaps.dwCaps;
        dwKind = dwCaps & (DDSCAPS_LOCALVIDMEM | DDSCAPS_NONLOCALVIDMEM);
        for (i = 0; i < pdd->cHeaps; i++)
        {
            pvm = &pdd->pvmList[i];
            if (!(pvm->dwFlags & VIDMEM_ISHEAP) ||
                (dwKind != 0 &&
                 !(dwKind & ((pvm->dwFlags & VIDMEM_ISNONLOCAL) ? DDSCAPS_NONLOCALVIDMEM : DDSCAPS_LOCALVIDMEM))) ||
                ((pvm->ddsCaps.dwCaps & dwCaps) && (pvm->ddsCapsAlt.dwCaps & dwCaps)))
            {
                continue;
            }
            VIDMEM_vQueryUsage(pvm->lpHeap, &cjHeapTotal, &cjHeapFree);
            cjTotal += cjHeapTotal;
            cjFree += cjHeapFree;
        }
        if (DDRAW_HOOKED(pdd->ddMiscCallbacks, DDHAL_MISCCB32_GETAVAILDRIVERMEMORY, GetAvailDriverMemory))
        {
            Data.lpDD = &pdd->ddGlobal;
            Data.dwTotal = 0;
            Data.dwFree = 0;
            Data.GetAvailDriverMemory = NULL;
            if (pdd->ddMiscCallbacks.GetAvailDriverMemory(&Data) == DDHAL_DRIVER_HANDLED && Data.ddRVal == DD_OK)
            {
                cjTotal += Data.dwTotal;
                cjFree += Data.dwFree;
            }
        }
    }
    Data.ddRVal = pLocal->bActive ? DD_OK : DDERR_SURFACELOST;
    DDRAW_vUnlock(ppdev);
    Data.dwTotal = cjTotal;
    Data.dwFree = cjFree;
    DDRAW_RETURN_FIELD(puGetAvailDriverMemoryData, Data, dwTotal);
    DDRAW_RETURN_FIELD(puGetAvailDriverMemoryData, Data, dwFree);
    DDRAW_RETURN_FIELD(puGetAvailDriverMemoryData, Data, ddRVal);
    return DDHAL_DRIVER_HANDLED;
}

DWORD
APIENTRY
NtGdiDdSetExclusiveMode(
    _In_ HANDLE hDirectDraw,
    _Inout_ PDD_SETEXCLUSIVEMODEDATA puSetExclusiveModeData)
{
    DD_SETEXCLUSIVEMODEDATA Data;
    PPDEVOBJ ppdev;
    PDDLOCALOBJ pLocal;
    PENGDIRECTDRAW pdd;

    if (!DDRAW_bCapture(&Data, puSetExclusiveModeData, sizeof(Data)))
        return DDHAL_DRIVER_NOTHANDLED;
    pLocal = DDRAW_pvLock(hDirectDraw, DdDirectDraw, &ppdev);
    if (pLocal == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    pdd = ppdev->pDirectDraw;
    Data.ddRVal = DD_OK;
    if (!pLocal->bActive)
    {
        Data.ddRVal = DDERR_SURFACELOST;
    }
    else if (!Data.dwEnterExcl)
    {
        DDRAW_vLeaveExclusiveMode(pdd, pLocal);
    }
    else if (!pLocal->bExclusive)
    {
        if (DDRAW_HOOKED(pdd->ddNtCallbacks, DDHAL_NTCB32_SETEXCLUSIVEMODE, SetExclusiveMode))
        {
            Data.lpDD = &pdd->ddGlobal;
            Data.dwReserved = 0;
            Data.SetExclusiveMode = NULL;
            if (pdd->ddNtCallbacks.SetExclusiveMode(&Data) != DDHAL_DRIVER_HANDLED)
                Data.ddRVal = DD_OK;
        }
        pLocal->bExclusive = Data.ddRVal == DD_OK;
    }
    DDRAW_vUnlock(ppdev);
    DDRAW_RETURN_FIELD(puSetExclusiveModeData, Data, ddRVal);
    return DDHAL_DRIVER_HANDLED;
}

DWORD
APIENTRY
NtGdiDdFlipToGDISurface(
    _In_ HANDLE hDirectDraw,
    _Inout_ PDD_FLIPTOGDISURFACEDATA puFlipToGDISurfaceData)
{
    DD_FLIPTOGDISURFACEDATA Data;
    PPDEVOBJ ppdev;
    PDDLOCALOBJ pLocal;
    PENGDIRECTDRAW pdd;
    DWORD dwResult = DDHAL_DRIVER_NOTHANDLED;

    if (!DDRAW_bCapture(&Data, puFlipToGDISurfaceData, sizeof(Data)))
        return DDHAL_DRIVER_NOTHANDLED;
    pLocal = DDRAW_pvLock(hDirectDraw, DdDirectDraw, &ppdev);
    if (pLocal == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    pdd = ppdev->pDirectDraw;
    if (pLocal->bActive &&
        DDRAW_HOOKED(pdd->ddNtCallbacks, DDHAL_NTCB32_FLIPTOGDISURFACE, FlipToGDISurface))
    {
        Data.lpDD = &pdd->ddGlobal;
        Data.dwReserved = 0;
        Data.FlipToGDISurface = NULL;
        dwResult = pdd->ddNtCallbacks.FlipToGDISurface(&Data);
    }
    DDRAW_vUnlock(ppdev);
    if (dwResult == DDHAL_DRIVER_HANDLED)
        DDRAW_RETURN_FIELD(puFlipToGDISurfaceData, Data, ddRVal);
    return dwResult;
}

HDC
APIENTRY
NtGdiDdGetDC(
    _In_ HANDLE hSurface,
    _In_ PALETTEENTRY *puColorTable)
{
    /* TODO: GDI drawing to DirectDraw surfaces; user mode draws through a locked surface instead */
    return NULL;
}

BOOL
APIENTRY
NtGdiDdReleaseDC(
    _In_ HANDLE hSurface)
{
    return FALSE;
}

BOOL
APIENTRY
NtGdiDdResetVisrgn(
    _In_ HANDLE hSurface,
    _In_ HWND hwnd)
{
    PPDEVOBJ ppdev;
    PDDSURFOBJ pSurf = DDRAW_pvLock(hSurface, DdSurface, &ppdev);

    if (pSurf == NULL)
        return FALSE;
    DDRAW_vUnlock(ppdev);
    return TRUE;
}

HANDLE
APIENTRY
NtGdiDdGetDxHandle(
    _In_opt_ HANDLE hDirectDraw,
    _In_opt_ HANDLE hSurface,
    _In_ BOOL bRelease)
{
    return NULL;
}

BOOL
APIENTRY
NtGdiDdSetGammaRamp(
    _In_ HANDLE hDirectDraw,
    _In_ HDC hdc,
    _In_ LPVOID lpGammaRamp)
{
    return NtGdiSetDeviceGammaRamp(hdc, lpGammaRamp);
}

PVOID
APIENTRY
EngAllocPrivateUserMem(
    _In_ PDD_SURFACE_LOCAL psl,
    _In_ SIZE_T cjMemSize,
    _In_ ULONG ulTag)
{
    return DDRAW_pvUserMemoryAlloc(cjMemSize);
}

VOID
APIENTRY
EngFreePrivateUserMem(
    _In_ PDD_SURFACE_LOCAL psl,
    _In_ PVOID pv)
{
    if (pv != NULL)
        DDRAW_vUserMemoryFree(pv);
}

PDD_SURFACE_LOCAL
APIENTRY
EngLockDirectDrawSurface(
    _In_ HANDLE hSurface)
{
    PDDSURFOBJ pSurf;

    DDRAW_vLockTable();
    pSurf = (PDDSURFOBJ)DDRAW_pLookup(hSurface, DdSurface);
    if (pSurf != NULL && !DDSURF_bUsable(pSurf))
        pSurf = NULL;
    if (pSurf != NULL)
        pSurf->cEngLocks++;
    DDRAW_vUnlockTable();
    return pSurf != NULL ? &pSurf->ddLocal : NULL;
}

BOOL
APIENTRY
EngUnlockDirectDrawSurface(
    _In_ PDD_SURFACE_LOCAL pSurface)
{
    PDDSURFOBJ pSurf;
    BOOLEAN bFree;

    if (pSurface == NULL)
        return FALSE;
    pSurf = CONTAINING_RECORD(pSurface, DDSURFOBJ, ddLocal);
    DDRAW_vLockTable();
    ASSERT(pSurf->cEngLocks != 0);
    bFree = --pSurf->cEngLocks == 0 && pSurf->bDeleted;
    DDRAW_vUnlockTable();
    if (bFree)
        ExFreePoolWithTag(pSurf, GDITAG_DDRAW);
    return TRUE;
}

HRESULT
APIENTRY
EngDxIoctl(
    _In_ ULONG ulIoctl,
    _Inout_ PVOID pBuffer,
    _In_ ULONG ulBufferSize)
{
    return DDERR_UNSUPPORTED;
}
