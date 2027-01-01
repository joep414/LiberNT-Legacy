/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D services of XDDM display drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "ddrawobj.h"

DBG_DEFAULT_CHANNEL(EngDev);

#define D3DOBJ_MAX_VERSION     5
#define D3DOBJ_MAX_BUFFER      0x1000000
#define D3DOBJ_MAX_COMMANDS    0x100000
#define D3DOBJ_COMMAND_GROWTH  0x4000
#define D3DOBJ_QUERY_VERSION   5
#define D3DOBJ_MAX_ATTACHED    128
#define D3DOBJ_STATES          (D3DNTHAL_TSS_RENDERSTATEBASE + D3DNTHAL_TSS_MAXSTAGES * D3DNTHAL_TSS_STATESPERSTAGE)

#define D3DOBJ_SWAP_VERTICES   (D3DNTHALDP2_SWAPVERTEXBUFFER | D3DNTHALDP2_REQVERTEXBUFSIZE)

#define D3DOBJ_BUFFER_MEMORY   (DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM | DDSCAPS_NONLOCALVIDMEM)
#define D3DOBJ_BUFFER_CAPS     (DDSCAPS_EXECUTEBUFFER | DDSCAPS_SYSTEMMEMORY | DDSCAPS_WRITEONLY | D3DOBJ_BUFFER_MEMORY)

#define D3DOBJ_QUERY_MAGIC     0xffffffff

typedef enum _D3DOBJ_QUERY_TYPE
{
    D3dQueryCaps8 = 0x01,
    D3dQueryFormatCount = 0x02,
    D3dQueryFormat = 0x03,
    D3dQueryRuntimeVersion = 0x04,
    D3dQueryCaps9 = 0x10,
    D3dQueryMultisampleLevels = 0x16,
    D3dQueryQueryCount = 0x21,
    D3dQueryQuery = 0x22,
    D3dQueryDdiVersion = 0x23
} D3DOBJ_QUERY_TYPE;

typedef struct _D3DOBJ_QUERY
{
    DWORD dwReserved;
    DWORD dwMagic;
    DWORD dwType;
    DWORD dwExpectedSize;
} D3DOBJ_QUERY;

typedef struct _D3DCONTEXTOBJ
{
    DDOBJECT Object;
    LIST_ENTRY Link;
    ULONG_PTR dwhDriver;
    DWORD dwVersion;
    BOOLEAN bLost;
    PVOID pvCommands;
    DD_SURFACE_LOCAL ddLocal;
    DD_SURFACE_MORE ddMore;
    DD_SURFACE_GLOBAL ddGlobal;
    DWORD adwStates[D3DOBJ_STATES];
} D3DCONTEXTOBJ, *PD3DCONTEXTOBJ;

VOID
DDSURF_vForget(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pSurf)
{
    PDD_ATTACHLIST pAttached = pSurf->ddLocal.lpAttachList, pAttachedFrom = pSurf->ddLocal.lpAttachListFrom;
    DD_CREATESURFACEEXDATA Data;

    ASSERT(pdd->b3d);
    ASSERT(pSurf->bRegistered);
    ASSERT(pSurf->ddMore.dwSurfaceHandle != 0);
    pSurf->ddLocal.lpAttachList = NULL;
    pSurf->ddLocal.lpAttachListFrom = NULL;
    pSurf->ddGlobal.fpVidMem = 0;
    RtlZeroMemory(&Data, sizeof(Data));
    Data.lpDDLcl = &pSurf->Object.pLocal->ddLocal;
    Data.lpDDSLcl = &pSurf->ddLocal;
    pdd->ddMisc2Callbacks.CreateSurfaceEx(&Data);
    pSurf->ddLocal.lpAttachList = pAttached;
    pSurf->ddLocal.lpAttachListFrom = pAttachedFrom;
    pSurf->bRegistered = FALSE;
}

static
VOID
D3DOBJ_vDestroyDriver(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PD3DCONTEXTOBJ pContext)
{
    D3DNTHAL_CONTEXTDESTROYDATA Data;

    if (pContext->bLost)
        return;
    ASSERT(pContext->dwhDriver != 0);
    RtlZeroMemory(&Data, sizeof(Data));
    Data.dwhContext = pContext->dwhDriver;
    pdd->d3dCallbacks.ContextDestroy(&Data);
    pContext->dwhDriver = 0;
    pContext->bLost = TRUE;
}

static
VOID
D3DOBJ_vDelete(
    _Inout_ PD3DCONTEXTOBJ pContext)
{
    ASSERT(pContext->bLost);
    ASSERT(pContext->dwhDriver == 0);
    RemoveEntryList(&pContext->Link);
    DDRAW_vRemoveHandle(&pContext->Object);
    if (pContext->pvCommands != NULL)
        ExFreePoolWithTag(pContext->pvCommands, GDITAG_DDRAW);
    ExFreePoolWithTag(pContext, GDITAG_DDRAW);
}

VOID
D3DOBJ_vLoseContexts(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDLOCALOBJ pLocal)
{
    PLIST_ENTRY ple;

    for (ple = pLocal->Contexts.Flink; ple != &pLocal->Contexts; ple = ple->Flink)
        D3DOBJ_vDestroyDriver(pdd, CONTAINING_RECORD(ple, D3DCONTEXTOBJ, Link));
}

VOID
D3DOBJ_vDeleteContexts(
    _Inout_ PDDLOCALOBJ pLocal)
{
    while (!IsListEmpty(&pLocal->Contexts))
        D3DOBJ_vDelete(CONTAINING_RECORD(pLocal->Contexts.Flink, D3DCONTEXTOBJ, Link));
}

VOID
D3DOBJ_vDestroyLocal(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDLOCALOBJ pLocal)
{
    DD_DESTROYDDLOCALDATA Data;

    if (!pLocal->bRegistered)
        return;
    pLocal->bRegistered = FALSE;
    if (!DDRAW_HOOKED(pdd->ddMisc2Callbacks, DDHAL_MISC2CB32_DESTROYDDLOCAL, DestroyDDLocal))
        return;
    RtlZeroMemory(&Data, sizeof(Data));
    Data.pDDLcl = &pLocal->ddLocal;
    pdd->ddMisc2Callbacks.DestroyDDLocal(&Data);
}

VOID
D3DOBJ_vDescribe(
    _In_ PENGDIRECTDRAW pdd,
    _Out_ LPD3DNTHAL_CALLBACKS pCallbacks,
    _Out_ LPD3DNTHAL_GLOBALDRIVERDATA pGlobal,
    _Out_ PDD_D3DBUFCALLBACKS pBuffers)
{
    RtlZeroMemory(pCallbacks, sizeof(*pCallbacks));
    RtlZeroMemory(pGlobal, sizeof(*pGlobal));
    RtlZeroMemory(pBuffers, sizeof(*pBuffers));
    if (!pdd->b3d)
        return;
    pCallbacks->dwSize = sizeof(*pCallbacks);
    *pGlobal = pdd->d3dGlobal;
    pGlobal->dwSize = sizeof(*pGlobal);
    pGlobal->lpTextureFormats = NULL;
    if (pdd->ddBufferCallbacks.dwFlags == 0)
        return;
    pBuffers->dwSize = sizeof(*pBuffers);
    pBuffers->dwFlags = pdd->ddBufferCallbacks.dwFlags;
}

static
BOOLEAN
D3DOBJ_bAllowedQuery(
    _In_ const D3DOBJ_QUERY *pQuery,
    _In_ DWORD cjExpected)
{
    if (cjExpected < sizeof(*pQuery) || cjExpected > D3DOBJ_INFO_SIZE || pQuery->dwMagic != D3DOBJ_QUERY_MAGIC ||
        pQuery->dwExpectedSize != cjExpected)
    {
        return FALSE;
    }
    switch (pQuery->dwType)
    {
        case D3dQueryCaps8:
        case D3dQueryFormatCount:
        case D3dQueryFormat:
        case D3dQueryRuntimeVersion:
        case D3dQueryCaps9:
        case D3dQueryMultisampleLevels:
        case D3dQueryQueryCount:
        case D3dQueryQuery:
        case D3dQueryDdiVersion:
            return TRUE;
        default:
            return FALSE;
    }
}

BOOLEAN
D3DOBJ_bQueryInfo(
    _Inout_ PENGDIRECTDRAW pdd,
    _In_ const GUID *pguid,
    _Inout_updates_bytes_(D3DOBJ_INFO_SIZE) PVOID pvData,
    _In_ DWORD cjExpected,
    _Out_ PDWORD pcjActual)
{
    D3DNTHAL_CALLBACKS3 *pCallbacks = pvData;
    DD_MISCELLANEOUS2CALLBACKS *pMisc = pvData;

    *pcjActual = 0;
    if (!pdd->b3d)
        return FALSE;
    if (IsEqualGUID(pguid, &GUID_D3DCallbacks3))
    {
        pCallbacks->dwSize = *pcjActual = sizeof(*pCallbacks);
        pCallbacks->dwFlags = pdd->d3dCallbacks3.dwFlags & (D3DNTHAL3_CB32_DRAWPRIMITIVES2 |
                                                            D3DNTHAL3_CB32_VALIDATETEXTURESTAGESTATE);
        return TRUE;
    }
    if (IsEqualGUID(pguid, &GUID_Miscellaneous2Callbacks))
    {
        pMisc->dwSize = *pcjActual = sizeof(*pMisc);
        pMisc->dwFlags = DDHAL_MISC2CB32_CREATESURFACEEX;
        return TRUE;
    }
    if (IsEqualGUID(pguid, &GUID_D3DExtendedCaps) || IsEqualGUID(pguid, &GUID_ZPixelFormats))
        return DDRAW_bQueryInfo(pdd, pguid, pvData, min(cjExpected, D3DOBJ_INFO_SIZE), pcjActual);
    if (IsEqualGUID(pguid, &GUID_DDStereoMode) && D3DOBJ_bAllowedQuery(pvData, cjExpected))
        return DDRAW_bAskDriver(pdd, pguid, pvData, cjExpected, pcjActual);
    return FALSE;
}

static
BOOLEAN
D3DOBJ_bSmallerLevel(
    _In_ PDDSURFOBJ pRoot,
    _In_ PDDSURFOBJ pFrom,
    _In_ PDDSURFOBJ pTo)
{
    const DD_SURFACE_GLOBAL *pLarge = &pFrom->ddGlobal, *pSmall = &pTo->ddGlobal;
    DWORD dwLarge = pFrom->ddMore.ddsCapsEx.dwVolumeDepth, dwSmall = pTo->ddMore.ddsCapsEx.dwVolumeDepth;

    if (!(pFrom->ddLocal.ddsCaps.dwCaps & DDSCAPS_TEXTURE) || !(pTo->ddLocal.ddsCaps.dwCaps & DDSCAPS_TEXTURE))
        return TRUE;
    if (pFrom == pRoot && (pTo->ddMore.ddsCapsEx.dwCaps2 & DDSCAPS2_CUBEMAP) &&
        !(pTo->ddMore.ddsCapsEx.dwCaps2 & DDSCAPS2_MIPMAPSUBLEVEL))
    {
        return pLarge->wWidth == pSmall->wWidth && pLarge->wHeight == pSmall->wHeight;
    }
    if (!(pTo->ddMore.ddsCapsEx.dwCaps2 & DDSCAPS2_VOLUME))
        dwLarge = dwSmall = 0;
    return pSmall->wWidth <= pLarge->wWidth && pSmall->wHeight <= pLarge->wHeight && dwSmall <= dwLarge &&
           (pSmall->wWidth < pLarge->wWidth || pSmall->wHeight < pLarge->wHeight || dwSmall < dwLarge);
}

static
HRESULT
D3DOBJ_hrCollect(
    _In_ PDDSURFOBJ pRoot,
    _Out_writes_to_(D3DOBJ_MAX_ATTACHED, *pcSurf) PDDSURFOBJ *apSurf,
    _Out_ PULONG pcSurf)
{
    PDD_ATTACHLIST pEntry;
    PDDSURFOBJ pSurf, pNext;
    ULONG i, c = 1;
    HRESULT hr = DD_OK;

    ASSERT(!pRoot->bVisited);
    apSurf[0] = pRoot;
    pRoot->bVisited = TRUE;
    for (i = 0; i < c && hr == DD_OK; i++)
    {
        pSurf = apSurf[i];
        if (!DDSURF_bUsable(pSurf))
            hr = DDERR_SURFACELOST;
        else if (pSurf->ddMore.dwSurfaceHandle == 0)
            hr = DDERR_INVALIDPARAMS;
        for (pEntry = pSurf->ddLocal.lpAttachList; pEntry != NULL && hr == DD_OK; pEntry = pEntry->lpLink)
        {
            pNext = CONTAINING_RECORD(pEntry->lpAttached, DDSURFOBJ, ddLocal);
            ASSERT(pNext->Object.pLocal == pRoot->Object.pLocal);
            if (!D3DOBJ_bSmallerLevel(pRoot, pSurf, pNext))
            {
                hr = DDERR_INVALIDPARAMS;
            }
            else if (!pNext->bVisited)
            {
                if (c == D3DOBJ_MAX_ATTACHED)
                {
                    hr = DDERR_INVALIDPARAMS;
                    break;
                }
                pNext->bVisited = TRUE;
                apSurf[c++] = pNext;
            }
        }
    }
    for (i = 0; i < c; i++)
        apSurf[i]->bVisited = FALSE;
    *pcSurf = c;
    return hr;
}

static
HRESULT
D3DOBJ_hrRegister(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pRoot,
    _In_ DWORD dwSurfaceHandle)
{
    PDDSURFOBJ apSurf[D3DOBJ_MAX_ATTACHED];
    DD_CREATESURFACEEXDATA Data;
    ULONG i, c;
    HRESULT hr;

    if (!pdd->b3d)
        return DDERR_UNSUPPORTED;
    if (!DDSURF_bUsable(pRoot))
        return DDERR_SURFACELOST;
    if (dwSurfaceHandle == 0 || !DDSURF_bSetHandle(pRoot, dwSurfaceHandle))
        return DDERR_INVALIDPARAMS;
    hr = D3DOBJ_hrCollect(pRoot, apSurf, &c);
    if (hr != DD_OK)
        return hr;

    for (i = 0; i < c; i++)
        apSurf[i]->bRegistered = TRUE;
    pRoot->Object.pLocal->bRegistered = TRUE;
    RtlZeroMemory(&Data, sizeof(Data));
    Data.lpDDLcl = &pRoot->Object.pLocal->ddLocal;
    Data.lpDDSLcl = &pRoot->ddLocal;
    if (pdd->ddMisc2Callbacks.CreateSurfaceEx(&Data) != DDHAL_DRIVER_HANDLED)
        return DDERR_UNSUPPORTED;
    return Data.ddRVal;
}

DWORD
APIENTRY
NtGdiDdCreateSurfaceEx(
    _In_ HANDLE hDirectDraw,
    _In_ HANDLE hSurface,
    _In_ DWORD dwSurfaceHandle)
{
    PPDEVOBJ ppdev;
    PDDLOCALOBJ pLocal = DDRAW_pvLock(hDirectDraw, DdDirectDraw, &ppdev);
    PDDSURFOBJ pSurf;
    HRESULT hr;

    if (pLocal == NULL)
        return DDERR_INVALIDPARAMS;
    pSurf = DDSURF_pSibling(hSurface, pLocal);
    if (pSurf == NULL)
        hr = DDERR_INVALIDPARAMS;
    else if (!pLocal->bActive)
        hr = DDERR_SURFACELOST;
    else
        hr = D3DOBJ_hrRegister(ppdev->pDirectDraw, pSurf, dwSurfaceHandle);
    DDRAW_vUnlock(ppdev);
    return hr;
}

static
HRESULT
D3DBUF_hrCheck(
    _In_ PENGDIRECTDRAW pdd,
    _In_ DWORD dwCaps,
    _In_ DWORD cj)
{
    if (!pdd->b3d)
        return DDERR_UNSUPPORTED;
    if (!(dwCaps & DDSCAPS_EXECUTEBUFFER) || (dwCaps & ~D3DOBJ_BUFFER_CAPS) ||
        ((dwCaps & DDSCAPS_SYSTEMMEMORY) && (dwCaps & D3DOBJ_BUFFER_MEMORY)))
    {
        return DDERR_INVALIDCAPS;
    }
    return cj != 0 && cj <= D3DOBJ_MAX_BUFFER ? DD_OK : DDERR_INVALIDPARAMS;
}

DWORD
APIENTRY
NtGdiDdCanCreateD3DBuffer(
    _In_ HANDLE hDirectDraw,
    _Inout_ PDD_CANCREATESURFACEDATA puCanCreateSurfaceData)
{
    DD_CANCREATESURFACEDATA Data;
    DDSURFACEDESC Desc;
    PENGDIRECTDRAW pdd;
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
    pdd = ppdev->pDirectDraw;
    if (pLocal->bActive)
        Data.ddRVal = D3DBUF_hrCheck(pdd, Desc.ddsCaps.dwCaps, Desc.dwLinearSize);
    else
        Data.ddRVal = DDERR_SURFACELOST;
    if (Data.ddRVal == DD_OK && DDRAW_HOOKED(pdd->ddBufferCallbacks, DDHAL_EXEBUFCB32_CANCREATEEXEBUF, CanCreateD3DBuffer))
    {
        Data.lpDD = &pdd->ddGlobal;
        Data.lpDDSurfaceDesc = &Desc;
        Data.bIsDifferentPixelFormat = FALSE;
        Data.CanCreateSurface = NULL;
        dwResult = pdd->ddBufferCallbacks.CanCreateD3DBuffer(&Data);
    }
    DDRAW_vUnlock(ppdev);
    DDRAW_RETURN_FIELD(puCanCreateSurfaceData, Data, ddRVal);
    return dwResult;
}

static
HRESULT
D3DBUF_hrPlace(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pSurf,
    _Inout_ DDSURFACEDESC *pDesc)
{
    PDD_SURFACE_LOCAL pDriver = &pSurf->ddLocal;
    DWORD dwResult, cj = pSurf->ddGlobal.dwLinearSize;
    DD_CREATESURFACEDATA Data;
    HRESULT hr;

    ASSERT(pSurf->Memory == DdMemoryNone);
    hr = D3DBUF_hrCheck(pdd, pSurf->ddLocal.ddsCaps.dwCaps, cj);
    if (hr != DD_OK)
        return hr;

    pSurf->ddGlobal.fpVidMem = 0;
    pSurf->ddGlobal.fpHeapOffset = 0;
    pSurf->ddGlobal.dwBlockSizeX = 0;
    pSurf->ddGlobal.dwBlockSizeY = 0;
    pSurf->ddGlobal.wWidth = 0;
    pSurf->ddGlobal.wHeight = 0;
    pSurf->pvm = NULL;
    if (!(pSurf->ddLocal.ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY) &&
        !(pSurf->ddMore.ddsCapsEx.dwCaps2 & DDSCAPS2_COMMANDBUFFER) &&
        DDRAW_HOOKED(pdd->ddBufferCallbacks, DDHAL_EXEBUFCB32_CREATEEXEBUF, CreateD3DBuffer))
    {
        pDesc->dwSize = sizeof(*pDesc);
        pDesc->dwFlags = DDSD_CAPS | DDSD_LINEARSIZE;
        pDesc->ddsCaps = pSurf->ddLocal.ddsCaps;
        pDesc->dwLinearSize = cj;
        pDesc->lpSurface = NULL;
        RtlZeroMemory(&Data, sizeof(Data));
        Data.lpDD = &pdd->ddGlobal;
        Data.lpDDSurfaceDesc = pDesc;
        Data.lplpSList = &pDriver;
        Data.dwSCnt = 1;
        dwResult = pdd->ddBufferCallbacks.CreateD3DBuffer(&Data);
        if (dwResult == DDHAL_DRIVER_HANDLED && Data.ddRVal != DD_OK)
            return Data.ddRVal;
        if (dwResult == DDHAL_DRIVER_HANDLED)
        {
            pSurf->ddLocal.ddsCaps.dwCaps &= ~DDSCAPS_SYSTEMMEMORY;
            pSurf->ddLocal.ddsCaps.dwCaps |= DDSCAPS_VIDEOMEMORY;
            return DDSURF_bMapDriverMemory(pdd, pSurf) ? DD_OK : DDERR_OUTOFMEMORY;
        }
        if (pSurf->ddGlobal.fpVidMem == DDHAL_PLEASEALLOC_BLOCKSIZE || pSurf->ddGlobal.fpVidMem == DDHAL_PLEASEALLOC_USERMEM)
        {
            pSurf->bNotifyDriver = TRUE;
            hr = DDSURF_hrPlaceHeap(pdd, pSurf, (LONG)cj);
            pSurf->ddGlobal.dwLinearSize = cj;
            if (hr != DD_OK)
                DDSURF_vAbandon(pdd, pSurf);
            return hr;
        }
    }

    ASSERT(pSurf->pUser == NULL);
    pSurf->pUser = DDRAW_pAllocateUserMemory(cj, 1);
    if (pSurf->pUser == NULL)
        return DDERR_OUTOFMEMORY;
    pSurf->ddLocal.ddsCaps.dwCaps &= ~D3DOBJ_BUFFER_MEMORY;
    pSurf->ddLocal.ddsCaps.dwCaps |= DDSCAPS_SYSTEMMEMORY;
    pSurf->ddGlobal.dwLinearSize = cj;
    pSurf->ddGlobal.fpVidMem = (FLATPTR)pSurf->pUser->pv;
    pSurf->Memory = DdMemoryUser;
    return DD_OK;
}

DWORD
APIENTRY
NtGdiDdCreateD3DBuffer(
    _In_ HANDLE hDirectDraw,
    _Inout_ HANDLE* hSurface,
    _Inout_ DDSURFACEDESC* puSurfaceDescription,
    _Inout_ DD_SURFACE_GLOBAL* puSurfaceGlobalData,
    _Inout_ DD_SURFACE_LOCAL* puSurfaceLocalData,
    _Inout_ DD_SURFACE_MORE* puSurfaceMoreData,
    _Inout_ DD_CREATESURFACEDATA* puCreateSurfaceData,
    _Inout_ HANDLE* puhSurface)
{
    DD_CREATESURFACEDATA Data;
    DDSURFACEDESC Desc;
    DD_SURFACE_GLOBAL ddGlobal;
    DD_SURFACE_LOCAL ddLocal;
    DD_SURFACE_MORE ddMore;
    HANDLE hBuffer;
    PDDLOCALOBJ pLocal;
    PDDSURFOBJ pSurf;
    PPDEVOBJ ppdev;
    BOOLEAN bNew;
    HRESULT hr;

    if (!DDRAW_bCapture(&Data, puCreateSurfaceData, sizeof(Data)) ||
        !DDRAW_bCapture(&Desc, puSurfaceDescription, sizeof(Desc)) ||
        !DDRAW_bCapture(&ddGlobal, puSurfaceGlobalData, sizeof(ddGlobal)) ||
        !DDRAW_bCapture(&ddLocal, puSurfaceLocalData, sizeof(ddLocal)) ||
        !DDRAW_bCapture(&ddMore, puSurfaceMoreData, sizeof(ddMore)) ||
        !DDRAW_bCapture(&hBuffer, hSurface, sizeof(hBuffer)) || Data.dwSCnt != 1)
    {
        return DDHAL_DRIVER_NOTHANDLED;
    }
    pLocal = DDRAW_pvLock(hDirectDraw, DdDirectDraw, &ppdev);
    if (pLocal == NULL)
        return DDHAL_DRIVER_NOTHANDLED;

    pSurf = DDSURF_pSibling(hBuffer, pLocal);
    bNew = pSurf == NULL;
    if (!pLocal->bActive)
        hr = DDERR_SURFACELOST;
    else
        hr = D3DBUF_hrCheck(ppdev->pDirectDraw, ddLocal.ddsCaps.dwCaps, ddGlobal.dwLinearSize);
    if (hr == DD_OK && pSurf != NULL && pSurf->Memory != DdMemoryNone)
        hr = DDERR_INVALIDPARAMS;
    if (hr == DD_OK)
    {
        if (bNew)
            pSurf = DDSURF_pCreate(pLocal);
        if (pSurf == NULL)
        {
            hr = DDERR_OUTOFMEMORY;
        }
        else
        {
            DDSURF_vFreeUserMemory(pSurf);
            pSurf->bLost = FALSE;
            hr = DDERR_INVALIDPARAMS;
            if (DDSURF_bDescribe(pSurf, &ddLocal, &ddMore, &ddGlobal))
                hr = D3DBUF_hrPlace(ppdev->pDirectDraw, pSurf, &Desc);
            if (hr != DD_OK && bNew)
            {
                DDSURF_vDelete(ppdev, pSurf);
            }
            else if (hr != DD_OK)
            {
                DDSURF_vReleaseMemory(ppdev, pSurf);
                pSurf->bLost = TRUE;
            }
        }
    }
    if (hr == DD_OK)
    {
        hBuffer = pSurf->Object.hObject;
        ddLocal.ddsCaps = pSurf->ddLocal.ddsCaps;
        ddGlobal.fpVidMem = pSurf->ddGlobal.fpVidMem;
        ddGlobal.dwLinearSize = pSurf->ddGlobal.dwLinearSize;
    }
    DDRAW_vUnlock(ppdev);

    if (hr == DD_OK && (!DDRAW_RETURN_FIELD(puSurfaceGlobalData, ddGlobal, fpVidMem) ||
                        !DDRAW_RETURN_FIELD(puSurfaceGlobalData, ddGlobal, dwLinearSize) ||
                        !DDRAW_RETURN_FIELD(puSurfaceLocalData, ddLocal, ddsCaps) ||
                        !DDRAW_bReturn(puhSurface, &hBuffer, sizeof(hBuffer))))
    {
        hr = DDERR_INVALIDPARAMS;
    }
    Data.ddRVal = hr;
    DDRAW_RETURN_FIELD(puCreateSurfaceData, Data, ddRVal);
    return DDHAL_DRIVER_HANDLED;
}

DWORD
APIENTRY
NtGdiDdDestroyD3DBuffer(
    _In_ HANDLE hSurface)
{
    PPDEVOBJ ppdev;
    PDDSURFOBJ pSurf = DDRAW_pvLock(hSurface, DdSurface, &ppdev);
    DWORD dwResult = DDHAL_DRIVER_NOTHANDLED;

    if (pSurf == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    if (DDSURF_bBuffer(pSurf))
    {
        DDSURF_vDelete(ppdev, pSurf);
        dwResult = DDHAL_DRIVER_HANDLED;
    }
    DDRAW_vUnlock(ppdev);
    return dwResult;
}

DWORD
APIENTRY
NtGdiDdLockD3D(
    _In_ HANDLE hSurface,
    _Inout_ PDD_LOCKDATA puLockData)
{
    return NtGdiDdLock(hSurface, puLockData, NULL);
}

DWORD
APIENTRY
NtGdiDdUnlockD3D(
    _In_ HANDLE hSurface,
    _Inout_ PDD_UNLOCKDATA puUnlockData)
{
    return NtGdiDdUnlock(hSurface, puUnlockData);
}

static
BOOLEAN
D3DOBJ_bTarget(
    _In_opt_ PDDSURFOBJ pSurf,
    _In_ DWORD dwCaps)
{
    return pSurf != NULL && DDSURF_bDrawable(pSurf) && pSurf->bRegistered && (pSurf->ddLocal.ddsCaps.dwCaps & dwCaps);
}

static
HRESULT
D3DOBJ_hrCreate(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDLOCALOBJ pLocal,
    _In_ PDDSURFOBJ pColor,
    _In_opt_ PDDSURFOBJ pDepth,
    _Inout_ PULONG_PTR pdwhContext)
{
    PD3DCONTEXTOBJ pContext;
    D3DNTHAL_CONTEXTCREATEDATA Data;
    BOOLEAN bInserted;
    DWORD dwResult;

    pContext = ExAllocatePoolZero(PagedPool, sizeof(*pContext), GDITAG_DDRAW);
    if (pContext == NULL)
        return DDERR_OUTOFMEMORY;
    pContext->bLost = TRUE;
    pContext->dwVersion = (DWORD)*pdwhContext;
    pContext->Object.Type = DdContext;
    pContext->Object.pLocal = pLocal;
    pContext->ddLocal.lpGbl = &pContext->ddGlobal;
    pContext->ddLocal.lpSurfMore = &pContext->ddMore;
    pContext->ddLocal.ddsCaps.dwCaps = DDSCAPS_EXECUTEBUFFER | DDSCAPS_SYSTEMMEMORY;
    pContext->ddMore.ddsCapsEx.dwCaps2 = DDSCAPS2_COMMANDBUFFER;
    DDRAW_vLockTable();
    bInserted = DDRAW_bInsertHandle(&pContext->Object);
    DDRAW_vUnlockTable();
    if (!bInserted)
    {
        ExFreePoolWithTag(pContext, GDITAG_DDRAW);
        return DDERR_OUTOFMEMORY;
    }
    InsertTailList(&pLocal->Contexts, &pContext->Link);

    pLocal->bRegistered = TRUE;
    RtlZeroMemory(&Data, sizeof(Data));
    Data.lpDDLcl = &pLocal->ddLocal;
    Data.lpDDSLcl = &pColor->ddLocal;
    Data.lpDDSZLcl = pDepth != NULL ? &pDepth->ddLocal : NULL;
    Data.dwPID = HandleToUlong(PsGetCurrentProcessId());
    Data.dwhContext = *pdwhContext;
    dwResult = pdd->d3dCallbacks.ContextCreate(&Data);
    if (dwResult != DDHAL_DRIVER_HANDLED)
        Data.ddrval = DDERR_UNSUPPORTED;
    else if (Data.ddrval == DD_OK && Data.dwhContext == 0)
        Data.ddrval = DDERR_GENERIC;
    if (Data.ddrval != DD_OK)
    {
        D3DOBJ_vDelete(pContext);
        return Data.ddrval;
    }
    pContext->dwhDriver = Data.dwhContext;
    pContext->bLost = FALSE;
    *pdwhContext = (ULONG_PTR)pContext->Object.hObject;
    return DD_OK;
}

static
BOOLEAN
D3DOBJ_bDestroy(
    _In_ ULONG_PTR dwhContext)
{
    PPDEVOBJ ppdev;
    PD3DCONTEXTOBJ pContext = DDRAW_pvLock((HANDLE)dwhContext, DdContext, &ppdev);

    if (pContext == NULL)
        return FALSE;
    D3DOBJ_vDestroyDriver(ppdev->pDirectDraw, pContext);
    D3DOBJ_vDelete(pContext);
    DDRAW_vUnlock(ppdev);
    return TRUE;
}

BOOL
APIENTRY
NtGdiD3dContextCreate(
    _In_ HANDLE hDirectDrawLocal,
    _In_ HANDLE hSurfColor,
    _In_ HANDLE hSurfZ,
    _Inout_ D3DNTHAL_CONTEXTCREATEI *pdcci)
{
    D3DNTHAL_CONTEXTCREATEI Data;
    PDDSURFOBJ pColor, pDepth;
    PDDLOCALOBJ pLocal;
    PPDEVOBJ ppdev;

    if (!DDRAW_bCapture(&Data, pdcci, sizeof(Data)))
        return FALSE;
    pLocal = DDRAW_pvLock(hDirectDrawLocal, DdDirectDraw, &ppdev);
    if (pLocal == NULL)
        return FALSE;
    pColor = DDSURF_pSibling(hSurfColor, pLocal);
    pDepth = DDSURF_pSibling(hSurfZ, pLocal);
    if (!pLocal->bActive || (pColor != NULL && pColor->bLost) || (pDepth != NULL && pDepth->bLost))
        Data.ddrval = DDERR_SURFACELOST;
    else if (!ppdev->pDirectDraw->b3d)
        Data.ddrval = DDERR_UNSUPPORTED;
    else if (Data.dwhContext > D3DOBJ_MAX_VERSION || !D3DOBJ_bTarget(pColor, DDSCAPS_3DDEVICE) ||
             (hSurfZ != NULL && !D3DOBJ_bTarget(pDepth, DDSCAPS_ZBUFFER)) ||
             (pDepth != NULL && (pDepth->ddGlobal.wWidth < pColor->ddGlobal.wWidth ||
                                 pDepth->ddGlobal.wHeight < pColor->ddGlobal.wHeight)))
        Data.ddrval = DDERR_INVALIDPARAMS;
    else
        Data.ddrval = D3DOBJ_hrCreate(ppdev->pDirectDraw, pLocal, pColor, pDepth, &Data.dwhContext);
    DDRAW_vUnlock(ppdev);

    if (Data.ddrval != DD_OK)
        return DDRAW_RETURN_FIELD(pdcci, Data, ddrval);
    if (DDRAW_RETURN_FIELD(pdcci, Data, dwhContext) && DDRAW_RETURN_FIELD(pdcci, Data, ddrval))
        return TRUE;

    D3DOBJ_bDestroy(Data.dwhContext);
    return FALSE;
}

DWORD
APIENTRY
NtGdiD3dContextDestroy(
    _In_ LPD3DNTHAL_CONTEXTDESTROYDATA pdcdd)
{
    D3DNTHAL_CONTEXTDESTROYDATA Data;

    if (!DDRAW_bCapture(&Data, pdcdd, sizeof(Data)) || !D3DOBJ_bDestroy(Data.dwhContext))
        return DDHAL_DRIVER_NOTHANDLED;
    Data.ddrval = DD_OK;
    DDRAW_RETURN_FIELD(pdcdd, Data, ddrval);
    return DDHAL_DRIVER_HANDLED;
}

static
HRESULT
D3DOBJ_hrCaptureCommands(
    _Inout_ PD3DCONTEXTOBJ pContext,
    _In_ const VOID *pvCommands,
    _In_ DWORD cj)
{
    HRESULT hr = DD_OK;
    PVOID pvNew;
    DWORD cjNew;

    if (cj > D3DOBJ_MAX_COMMANDS)
        return DDERR_INVALIDPARAMS;
    if (pContext->pvCommands == NULL || cj > pContext->ddGlobal.dwLinearSize)
    {
        cjNew = ALIGN_UP_BY(max(cj, 1), D3DOBJ_COMMAND_GROWTH);
        pvNew = ExAllocatePoolZero(PagedPool, cjNew, GDITAG_DDRAW);
        if (pvNew == NULL)
            return DDERR_OUTOFMEMORY;
        if (pContext->pvCommands != NULL)
            ExFreePoolWithTag(pContext->pvCommands, GDITAG_DDRAW);
        pContext->pvCommands = pvNew;
        pContext->ddGlobal.dwLinearSize = cjNew;
    }
    pContext->ddGlobal.fpVidMem = (FLATPTR)pContext->pvCommands;
    _SEH2_TRY
    {
        ProbeForRead(pvCommands, cj, sizeof(UCHAR));
        RtlCopyMemory(pContext->pvCommands, pvCommands, cj);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        hr = DDERR_INVALIDPARAMS;
    }
    _SEH2_END;
    return hr;
}

static
DWORD
D3DOBJ_cjReturnResponse(
    _In_ const D3DCONTEXTOBJ *pContext,
    _Out_ PVOID pvBuffer,
    _In_ DWORD cjBuffer,
    _In_ DWORD cjResponse)
{
    DWORD cj = min(min(cjResponse, cjBuffer), pContext->ddGlobal.dwLinearSize);

    ASSERT(pContext->pvCommands != NULL);
    _SEH2_TRY
    {
        ProbeForWrite(pvBuffer, cj, sizeof(UCHAR));
        RtlCopyMemory(pvBuffer, pContext->pvCommands, cj);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        cj = 0;
    }
    _SEH2_END;
    return cj;
}

static
HRESULT
D3DOBJ_hrFindBuffer(
    _In_opt_ HANDLE hBuffer,
    _In_ PDDLOCALOBJ pLocal,
    _In_ DWORD dwOffset,
    _In_ ULONGLONG cj,
    _Out_ PDDSURFOBJ *ppSurf)
{
    PDDSURFOBJ pSurf = DDSURF_pSibling(hBuffer, pLocal);

    *ppSurf = pSurf;
    if (pSurf == NULL || !DDSURF_bBuffer(pSurf))
        return DDERR_INVALIDPARAMS;
    if (!DDSURF_bUsable(pSurf))
        return DDERR_SURFACELOST;
    if (dwOffset > pSurf->ddGlobal.dwLinearSize || cj > pSurf->ddGlobal.dwLinearSize - dwOffset)
        return DDERR_INVALIDPARAMS;
    return DD_OK;
}

static
HRESULT
D3DOBJ_hrDraw(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PD3DCONTEXTOBJ pContext,
    _In_ HANDLE hCmdBuf,
    _In_ HANDLE hVBuf,
    _Inout_ LPD3DNTHAL_DRAWPRIMITIVES2DATA pData,
    _Out_ PDDSURFOBJ *ppSwapped)
{
    PDDLOCALOBJ pLocal = pContext->Object.pLocal;
    ULONGLONG cjVertices = (ULONGLONG)pData->dwVertexLength * pData->dwVertexSize;
    PDDSURFOBJ pCommands, pVertices = NULL;
    D3DNTHAL_DRAWPRIMITIVES2DATA Data;
    PVOID pvUser = pData->lpVertices;
    HANDLE hSecure = NULL;
    HRESULT hr;

    *ppSwapped = NULL;
    if (pContext->bLost)
        return DDERR_SURFACELOST;
    ASSERT(pLocal->bActive);
    if (pData->dwFlags & D3DNTHALDP2_EXECUTEBUFFER)
        return DDERR_UNSUPPORTED;
    hr = D3DOBJ_hrFindBuffer(hCmdBuf, pLocal, pData->dwCommandOffset, pData->dwCommandLength, &pCommands);
    if (hr != DD_OK)
        return hr;
    if (!DDSURF_bSystem(pCommands) || (pData->dwVertexLength != 0 && pData->dwVertexSize == 0))
        return DDERR_INVALIDPARAMS;

    RtlZeroMemory(&Data, sizeof(Data));
    if (pData->dwFlags & D3DNTHALDP2_USERMEMVERTICES)
    {
        if (cjVertices > D3DOBJ_MAX_BUFFER || (ULONG_PTR)pvUser + pData->dwVertexOffset < (ULONG_PTR)pvUser ||
            (cjVertices != 0 && pvUser == NULL))
        {
            return DDERR_INVALIDPARAMS;
        }
        Data.dwFlags = D3DNTHALDP2_USERMEMVERTICES;
        Data.lpVertices = pvUser;
    }
    else if (hVBuf != NULL)
    {
        hr = D3DOBJ_hrFindBuffer(hVBuf, pLocal, pData->dwVertexOffset, cjVertices, &pVertices);
        if (hr != DD_OK)
            return hr;
        Data.lpDDVertex = &pVertices->ddLocal;
        if (pVertices->Memory == DdMemoryDriver)
            Data.dwFlags = pData->dwFlags & D3DOBJ_SWAP_VERTICES;
    }
    else if (cjVertices != 0)
    {
        return DDERR_INVALIDPARAMS;
    }

    hr = D3DOBJ_hrCaptureCommands(pContext, (PVOID)(pCommands->ddGlobal.fpVidMem + pData->dwCommandOffset),
                                  pData->dwCommandLength);
    if (hr != DD_OK)
        return hr;
    if ((Data.dwFlags & D3DNTHALDP2_USERMEMVERTICES) && cjVertices != 0)
    {
        hSecure = EngSecureMemForRead((PBYTE)pvUser + pData->dwVertexOffset, (ULONG)cjVertices);
        if (hSecure == NULL)
            return DDERR_INVALIDPARAMS;
    }

    Data.dwhContext = pContext->dwhDriver;
    Data.dwVertexType = pData->dwVertexType;
    Data.lpDDCommands = &pContext->ddLocal;
    Data.dwCommandLength = pData->dwCommandLength;
    Data.dwVertexOffset = pData->dwVertexOffset;
    Data.dwVertexLength = pData->dwVertexLength;
    Data.dwReqVertexBufSize = (Data.dwFlags & D3DOBJ_SWAP_VERTICES) ? min(pData->dwReqVertexBufSize, D3DOBJ_MAX_BUFFER) : 0;
    Data.lpdwRStates = pContext->adwStates;
    Data.dwVertexSize = pData->dwVertexSize;
    if (pdd->d3dCallbacks3.DrawPrimitives2(&Data) != DDHAL_DRIVER_HANDLED)
        Data.ddrval = DDERR_UNSUPPORTED;
    if (hSecure != NULL)
        EngUnsecureMem(hSecure);
    if (Data.dwFlags & D3DOBJ_SWAP_VERTICES)
        *ppSwapped = pVertices;
    if (Data.ddrval == DD_OK && pContext->dwVersion >= D3DOBJ_QUERY_VERSION)
    {
        pData->dwErrorOffset = D3DOBJ_cjReturnResponse(pContext,
                                                       (PVOID)(pCommands->ddGlobal.fpVidMem + pData->dwCommandOffset),
                                                       pCommands->ddGlobal.dwLinearSize - pData->dwCommandOffset,
                                                       Data.dwErrorOffset);
    }
    else
    {
        pData->dwErrorOffset = Data.dwErrorOffset + pData->dwCommandOffset;
    }
    return Data.ddrval;
}

DWORD
APIENTRY
NtGdiD3dDrawPrimitives2(
    _In_ HANDLE hCmdBuf,
    _In_ HANDLE hVBuf,
    _Inout_ LPD3DNTHAL_DRAWPRIMITIVES2DATA pded,
    _Inout_ FLATPTR* pfpVidMemCmd,
    _Inout_ DWORD* pdwSizeCmd,
    _Inout_ FLATPTR* pfpVidMemVtx,
    _Inout_ DWORD* pdwSizeVtx)
{
    D3DNTHAL_DRAWPRIMITIVES2DATA Data;
    PD3DCONTEXTOBJ pContext;
    PDDSURFOBJ pSwapped;
    PPDEVOBJ ppdev;
    FLATPTR fpVertices = 0;
    DWORD cjVertices = 0;
    BOOLEAN bSwapped;

    if (!DDRAW_bCapture(&Data, pded, sizeof(Data)))
        return DDHAL_DRIVER_NOTHANDLED;
    pContext = DDRAW_pvLock((HANDLE)Data.dwhContext, DdContext, &ppdev);
    if (pContext == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    Data.dwErrorOffset = 0;
    Data.ddrval = D3DOBJ_hrDraw(ppdev->pDirectDraw, pContext, hCmdBuf, hVBuf, &Data, &pSwapped);
    bSwapped = pSwapped != NULL;
    if (bSwapped)
    {
        fpVertices = pSwapped->ddGlobal.fpVidMem;
        cjVertices = pSwapped->ddGlobal.dwLinearSize;
    }
    DDRAW_vUnlock(ppdev);

    if (bSwapped && pfpVidMemVtx != NULL)
        DDRAW_bReturn(pfpVidMemVtx, &fpVertices, sizeof(fpVertices));
    if (bSwapped && pdwSizeVtx != NULL)
        DDRAW_bReturn(pdwSizeVtx, &cjVertices, sizeof(cjVertices));
    DDRAW_RETURN_FIELD(pded, Data, dwErrorOffset);
    DDRAW_RETURN_FIELD(pded, Data, ddrval);
    return DDHAL_DRIVER_HANDLED;
}

DWORD
APIENTRY
NtGdiD3dValidateTextureStageState(
    _Inout_ LPD3DNTHAL_VALIDATETEXTURESTAGESTATEDATA pData)
{
    D3DNTHAL_VALIDATETEXTURESTAGESTATEDATA Data;
    PD3DCONTEXTOBJ pContext;
    PENGDIRECTDRAW pdd;
    PPDEVOBJ ppdev;
    DWORD dwResult = DDHAL_DRIVER_HANDLED;

    if (!DDRAW_bCapture(&Data, pData, sizeof(Data)))
        return DDHAL_DRIVER_NOTHANDLED;
    pContext = DDRAW_pvLock((HANDLE)Data.dwhContext, DdContext, &ppdev);
    if (pContext == NULL)
        return DDHAL_DRIVER_NOTHANDLED;
    pdd = ppdev->pDirectDraw;
    RtlZeroMemory(&Data, sizeof(Data));
    Data.dwhContext = pContext->dwhDriver;
    if (pContext->bLost)
        Data.ddrval = DDERR_SURFACELOST;
    else if (DDRAW_HOOKED(pdd->d3dCallbacks3, D3DNTHAL3_CB32_VALIDATETEXTURESTAGESTATE, ValidateTextureStageState))
        dwResult = pdd->d3dCallbacks3.ValidateTextureStageState(&Data);
    else
        dwResult = DDHAL_DRIVER_NOTHANDLED;
    DDRAW_vUnlock(ppdev);
    if (dwResult == DDHAL_DRIVER_HANDLED)
    {
        DDRAW_RETURN_FIELD(pData, Data, dwNumPasses);
        DDRAW_RETURN_FIELD(pData, Data, ddrval);
    }
    return dwResult;
}
