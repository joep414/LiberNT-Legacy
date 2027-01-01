/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DirectDraw and Direct3D objects of a process on XDDM display drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "../eng/ddobj.h"

#define DDSURF_MAX_CHAIN     128
#define DDSURF_MAX_HANDLE    MAXUSHORT
#define DDSURF_MAX_MEMORY    0x10000000
#define D3DOBJ_INFO_SIZE     1024

typedef enum _DDOBJTYPE
{
    DdDirectDraw = 1,
    DdSurface,
    DdContext
} DDOBJTYPE;

typedef struct _DDLOCALOBJ *PDDLOCALOBJ;

typedef struct _DDOBJECT
{
    DDOBJTYPE Type;
    HANDLE hObject;
    PDDLOCALOBJ pLocal;
} DDOBJECT, *PDDOBJECT;

typedef struct _DDAGPVIEW
{
    LIST_ENTRY Link;
    PVIDEOMEMORY pvm;
    WIN32K_AGP_SERVICES AgpServices;
    PVOID pvContext;
    FLATPTR fpView;
    BOOLEAN bStale;
} DDAGPVIEW, *PDDAGPVIEW;

typedef struct _DDLOCALOBJ
{
    DDOBJECT Object;
    DD_DIRECTDRAW_LOCAL ddLocal;
    LIST_ENTRY Link;
    LIST_ENTRY Contexts;
    struct _DDSURFOBJ **ppSurfaceHandles;
    ULONG cSurfaceHandles;
    LIST_ENTRY Surfaces;
    LIST_ENTRY AgpViews;
    PEPROCESS Process;
    PPDEVOBJ ppdev;
    BOOLEAN bActive;
    BOOLEAN bExclusive;
    BOOLEAN bMapped;
    BOOLEAN bStale;
    BOOLEAN bRegistered;
    FLATPTR fpProcess;
    FLATPTR fpStale;
    ULONG cStaleLocks;
} DDLOCALOBJ;

typedef enum _DDSURFMEMORY
{
    DdMemoryNone,
    DdMemoryPrimary,
    DdMemoryDriver,
    DdMemoryHeap,
    DdMemoryUser
} DDSURFMEMORY;

typedef struct _DDUSERMEMORY
{
    PVOID pv;
    HANDLE hSecure;
    ULONG cReferences;
} DDUSERMEMORY, *PDDUSERMEMORY;

typedef struct _DDSURFOBJ
{
    DDOBJECT Object;
    LIST_ENTRY Link;
    DD_SURFACE_LOCAL ddLocal;
    DD_SURFACE_MORE ddMore;
    DD_SURFACE_GLOBAL ddGlobal;
    DDSURFMEMORY Memory;
    BOOLEAN bNotifyDriver;
    BOOLEAN bLost;
    BOOLEAN bPointerExcluded;
    BOOLEAN bDeleted;
    BOOLEAN bAgpView;
    BOOLEAN bRegistered;
    BOOLEAN bVisited;
    PVIDEOMEMORY pvm;
    PDDUSERMEMORY pUser;
    ULONG cLocks;
    ULONG cStaleLocks;
    ULONG cEngLocks;
} DDSURFOBJ, *PDDSURFOBJ;

#define DDRAW_RETURN_FIELD(puData, Data, Field) DDRAW_bReturn(&(puData)->Field, &(Data).Field, sizeof((Data).Field))

VOID
DDRAW_vLockTable(VOID);

VOID
DDRAW_vUnlockTable(VOID);

BOOLEAN
DDRAW_bInsertHandle(
    _Inout_ PDDOBJECT pObject);

VOID
DDRAW_vRemoveHandle(
    _Inout_ PDDOBJECT pObject);

PVOID
DDRAW_pvLock(
    _In_opt_ HANDLE hObject,
    _In_ DDOBJTYPE Type,
    _Out_ PPDEVOBJ *pppdev);

VOID
DDRAW_vUnlock(
    _In_ PPDEVOBJ ppdev);

PDDSURFOBJ
DDSURF_pSibling(
    _In_opt_ HANDLE hSurface,
    _In_ PDDLOCALOBJ pLocal);

BOOLEAN
DDRAW_bCapture(
    _Out_writes_bytes_(cj) PVOID pvData,
    _In_opt_ const VOID *pvUser,
    _In_ SIZE_T cj);

BOOLEAN
DDRAW_bReturn(
    _Out_writes_bytes_(cj) PVOID pvUser,
    _In_ const VOID *pvData,
    _In_ SIZE_T cj);

BOOLEAN
DDSURF_bUsable(
    _In_ PDDSURFOBJ pSurf);

BOOLEAN
DDSURF_bSystem(
    _In_ PDDSURFOBJ pSurf);

BOOLEAN
DDSURF_bBuffer(
    _In_ PDDSURFOBJ pSurf);

BOOLEAN
DDSURF_bDrawable(
    _In_ PDDSURFOBJ pSurf);

VOID
DDSURF_vFreeUserMemory(
    _Inout_ PDDSURFOBJ pSurf);

HRESULT
DDSURF_hrPlaceHeap(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pSurf,
    _In_ LONG lLine);

VOID
DDSURF_vAbandon(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pSurf);

VOID
DDSURF_vReleaseMemory(
    _Inout_ PPDEVOBJ ppdev,
    _Inout_ PDDSURFOBJ pSurf);

VOID
DDSURF_vDelete(
    _Inout_ PPDEVOBJ ppdev,
    _Inout_ PDDSURFOBJ pSurf);

PDDSURFOBJ
DDSURF_pCreate(
    _Inout_ PDDLOCALOBJ pLocal);

_Requires_lock_held_(*pdd->ppdev->hsemDevLock)
VOID
DDSURF_vForget(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pSurf);

_Requires_lock_held_(*pdd->ppdev->hsemDevLock)
VOID
D3DOBJ_vLoseContexts(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDLOCALOBJ pLocal);

VOID
D3DOBJ_vDeleteContexts(
    _Inout_ PDDLOCALOBJ pLocal);

_Requires_lock_held_(*pdd->ppdev->hsemDevLock)
VOID
D3DOBJ_vDestroyLocal(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDLOCALOBJ pLocal);

BOOLEAN
DDSURF_bSetHandle(
    _Inout_ PDDSURFOBJ pSurf,
    _In_ DWORD dwHandle);

BOOLEAN
DDSURF_bDescribe(
    _Inout_ PDDSURFOBJ pSurf,
    _In_ const DD_SURFACE_LOCAL *pLocal,
    _In_ const DD_SURFACE_MORE *pMore,
    _In_ const DD_SURFACE_GLOBAL *pGlobal);

PDDUSERMEMORY
DDRAW_pAllocateUserMemory(
    _In_ ULONG cj,
    _In_ ULONG cReferences);

BOOLEAN
DDSURF_bMapDriverMemory(
    _Inout_ PENGDIRECTDRAW pdd,
    _Inout_ PDDSURFOBJ pSurf);

VOID
D3DOBJ_vDescribe(
    _In_ PENGDIRECTDRAW pdd,
    _Out_ LPD3DNTHAL_CALLBACKS pCallbacks,
    _Out_ LPD3DNTHAL_GLOBALDRIVERDATA pGlobal,
    _Out_ PDD_D3DBUFCALLBACKS pBuffers);

_Requires_lock_held_(*pdd->ppdev->hsemDevLock)
BOOLEAN
D3DOBJ_bQueryInfo(
    _Inout_ PENGDIRECTDRAW pdd,
    _In_ const GUID *pguid,
    _Inout_updates_bytes_(D3DOBJ_INFO_SIZE) PVOID pvData,
    _In_ DWORD cjExpected,
    _Out_ PDWORD pcjActual);
