/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel DirectDraw objects and surfaces of an XDDM display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/ntgdi/ddraw.c"
#define DbgDefaultChannel DbgDefaultChannel3d
#include "subsystems/win/win32k/gdi/ntgdi/ddraw3d.c"
#undef DbgDefaultChannel
#define DbgDefaultChannel DbgDefaultChannelDdobj
#include "subsystems/win/win32k/gdi/eng/ddobj.c"
#undef DbgDefaultChannel
#define DbgDefaultChannel DbgDefaultChannelVidmem
#include "subsystems/win/win32k/gdi/eng/vidmem.c"
#undef DbgDefaultChannel
#include <hostrt.h>

const GUID GUID_MiscellaneousCallbacks = { 0xefd60cc0, 0x49e7, 0x11d0, { 0x88, 0x9d, 0x00, 0xaa, 0x00, 0xbb, 0xb7, 0x6a } };
const GUID GUID_Miscellaneous2Callbacks = { 0x406b2f00, 0x3e5a, 0x11d1, { 0xb6, 0x40, 0x00, 0xaa, 0x00, 0xa1, 0xf9, 0x6a } };
const GUID GUID_D3DCallbacks2 = { 0x0ba584e1, 0x70b6, 0x11d0, { 0x88, 0x9d, 0x00, 0xaa, 0x00, 0xbb, 0xb7, 0x6a } };
const GUID GUID_D3DCallbacks3 = { 0xddf41230, 0xec0a, 0x11d0, { 0xa9, 0xb6, 0x00, 0xaa, 0x00, 0xc0, 0x99, 0x3e } };
const GUID GUID_D3DExtendedCaps = { 0x7de41f80, 0x9d93, 0x11d0, { 0x89, 0xab, 0x00, 0xa0, 0xc9, 0x05, 0x41, 0x29 } };
const GUID GUID_ZPixelFormats = { 0x93869880, 0x36cf, 0x11d1, { 0x9b, 0x1b, 0x00, 0xaa, 0x00, 0xbb, 0xb8, 0xae } };
const GUID GUID_D3DParseUnknownCommandCallback = { 0x2e04ffa0, 0x98e4, 0x11d1, { 0x8c, 0xe1, 0x00, 0xa0, 0xc9, 0x06, 0x29, 0xa8 } };
const GUID GUID_DDStereoMode = { 0xf828169c, 0xa8e8, 0x11d2, { 0xa1, 0xf2, 0x00, 0xa0, 0xc9, 0x83, 0xea, 0xf6 } };
const GUID GUID_NTCallbacks = { 0x6fe9ecde, 0xdf89, 0x11d1, { 0x9d, 0xb0, 0x00, 0x60, 0x08, 0x27, 0x71, 0xba } };
const GUID GUID_NonLocalVidMemCaps = { 0x86c4fa80, 0x8d84, 0x11d0, { 0x94, 0xe8, 0x00, 0xc0, 0x4f, 0xc3, 0x41, 0x37 } };
const GUID GUID_DDMoreCaps = { 0x880baf30, 0xb030, 0x11d0, { 0x8e, 0xa7, 0x00, 0x60, 0x97, 0x97, 0xea, 0x5b } };
const GUID GUID_DDMoreSurfaceCaps = { 0x3b8a0466, 0xf269, 0x11d1, { 0x88, 0x0b, 0x00, 0xc0, 0x4f, 0xd9, 0x30, 0xc5 } };

const GUID GUID_UpdateNonLocalHeap = { 0x42e02f17, 0x7b41, 0x11d2, { 0x8b, 0xff, 0x00, 0xa0, 0xc9, 0x83, 0xea, 0xf6 } };

#define APERTURE 0xE0000000u
#define AGP_PAGES 64
#define AGP_TEXTURE (DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY | DDSCAPS_NONLOCALVIDMEM)
#define VIEW_A 0x50000000u
#define VIEW_B 0x60000000u
#define PITCH 4096
#define VISIBLE (600 * PITCH)
#define HEAP_LINES 168
#define OFFSCREEN (DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY)

enum { PlaceRuntime, PlaceDriver, PlaceUser, PlaceBlock, PlaceFail, PlaceAgp, PlacePrivate };

static struct
{
    LONG cEnable, cDisable, cCreate, cDestroy, cBlt, cFlip, cLock, cUnlock, cMap, cUnmap, cExclusive, cFree, cToGdi;
    LONG Placement, cStillDrawing, cFreeable, bLockHandled, bRefuseEnable, bMapFails;
    ULONG_PTR dwBltData;
    DWORD dwBltFlags;
    DDCOLORKEY ckSrc;
    PDD_SURFACE_LOCAL pFlipTarget;
    FLATPTR fpHeld;
    DWORD cAgpPages, cHeapUpdates;
    BOOLEAN bHeapRefused;
    DD_UPDATENONLOCALHEAPDATA Heap;
} Drv;

static struct
{
    LONG cReferences, cReservations, cViews, cReserved, cUnmapped;
    BOOLEAN bPresent, bNoCommit, bNoView;
    PEPROCESS ViewProcess[8];
} Agp;

typedef struct _TEST_LOCK
{
    LONG Held;
} TEST_LOCK, *PTEST_LOCK;

static EPROCESS ProcessA, ProcessB;
static PEPROCESS pCurrentProcess = &ProcessA;
static LONG cMemoryA, cMemoryB, cUserBlocks, cErrors, cCritical, bUserMemoryFails;
static LONG cUnmappedViews, cDelays, cPointerOn, cPointerOff, cEvicted, bEvictable;
static LONG Allocations;
static TEST_LOCK DevLock;
static PDEVOBJ Pdev;
static LDEVOBJ Display = { .ldevtype = LDEV_DEVICE_DISPLAY }, Meta = { .ldevtype = LDEV_DEVICE_META };
static BASEOBJECT Font = { .hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_FONT_TYPE };
static DC Screen;
static LIST_ENTRY Dfb;
static HRESULT hrCreate;
static DD_SURFACE_GLOBAL gblLast;
static DWORD dwLastCaps;
static PVOID pvLocked;

#define DRIVER_CALL() HOST_CHECK(EngIsSemaphoreOwnedByCurrentThread(Pdev.hsemDevLock))
#define DRIVER_DD(p) do { DRIVER_CALL(); HOST_CHECK((p)->lpDD->dhpdev == Pdev.dhpdev); } while (0)

ULONG __cdecl DbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, ...)
{
    cErrors++;
    return 0;
}

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
VOID SOLID_vForgetAll(VOID) { }
PEPROCESS NTAPI IoGetCurrentProcess(VOID) { return pCurrentProcess; }
VOID NTAPI KeEnterCriticalRegion(VOID) { cCritical++; }
VOID NTAPI KeLeaveCriticalRegion(VOID) { HOST_CHECK(cCritical > 0); cCritical--; }

VOID NTAPI KeStackAttachProcess(PRKPROCESS Process, PRKAPC_STATE ApcState)
{
    ApcState->Process = &pCurrentProcess->Pcb;
    pCurrentProcess = CONTAINING_RECORD(Process, EPROCESS, Pcb);
}

VOID NTAPI KeUnstackDetachProcess(PRKAPC_STATE ApcState)
{
    pCurrentProcess = CONTAINING_RECORD(ApcState->Process, EPROCESS, Pcb);
}

static LONG cSecured;

static PLONG CurrentMemory(VOID)
{
    return pCurrentProcess == &ProcessA ? &cMemoryA : &cMemoryB;
}

NTSTATUS NTAPI ZwAllocateVirtualMemory(HANDLE ProcessHandle, PVOID *BaseAddress, ULONG_PTR ZeroBits, PSIZE_T RegionSize,
                                       ULONG AllocationType, ULONG Protect)
{
    if (bUserMemoryFails)
        return STATUS_NO_MEMORY;
    *BaseAddress = calloc(1, *RegionSize);
    cUserBlocks++;
    (*CurrentMemory())++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwFreeVirtualMemory(HANDLE ProcessHandle, PVOID *BaseAddress, PSIZE_T RegionSize, ULONG FreeType)
{
    HOST_CHECK(*CurrentMemory() > 0);
    free(*BaseAddress);
    cUserBlocks--;
    (*CurrentMemory())--;
    return STATUS_SUCCESS;
}

HANDLE APIENTRY EngSecureMem(PVOID Address, ULONG Length)
{
    HOST_CHECK(Address != NULL && Length != 0);
    cSecured++;
    return (HANDLE)&cSecured;
}

VOID APIENTRY EngUnsecureMem(HANDLE hSecure)
{
    HOST_CHECK(hSecure == (HANDLE)&cSecured && cSecured > 0);
    cSecured--;
}

NTSTATUS NTAPI ZwUnmapViewOfSection(HANDLE ProcessHandle, PVOID BaseAddress)
{
    HOST_CHECK(BaseAddress != NULL);
    HOST_CHECK(pCurrentProcess == &ProcessA);
    cUnmappedViews++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    cDelays++;
    return STATUS_SUCCESS;
}

HSEMAPHORE APIENTRY EngCreateSemaphore(VOID) { return (HSEMAPHORE)calloc(1, sizeof(TEST_LOCK)); }
VOID APIENTRY EngDeleteSemaphore(HSEMAPHORE hsem) { HOST_CHECK(((PTEST_LOCK)hsem)->Held == 0); free(hsem); }
VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE hsem) { ((PTEST_LOCK)hsem)->Held++; }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE hsem) { HOST_CHECK(((PTEST_LOCK)hsem)->Held > 0); ((PTEST_LOCK)hsem)->Held--; }
BOOL APIENTRY EngIsSemaphoreOwnedByCurrentThread(HSEMAPHORE hsem) { return ((PTEST_LOCK)hsem)->Held != 0; }

VOID NTAPI PDEVOBJ_vRelease(PPDEVOBJ ppdev)
{
    HOST_CHECK(!EngIsSemaphoreOwnedByCurrentThread(ppdev->hsemDevLock));
    HOST_CHECK(ppdev->cPdevRefs > 1);
    ppdev->cPdevRefs--;
}

PGDIOBJ NTAPI GDIOBJ_LockObject(HGDIOBJ hobj, UCHAR objt) { return (PGDIOBJ)hobj; }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ pobj) { }
BOOL APIENTRY NtGdiSetDeviceGammaRamp(HDC hdc, LPVOID lpGammaRamp) { return FALSE; }

BOOL NTAPI MouseSafetyOnDrawStart(PPDEVOBJ ppdev, LONG HazardX1, LONG HazardY1, LONG HazardX2, LONG HazardY2)
{
    cPointerOff++;
    ppdev->SafetyRemoveCount++;
    return TRUE;
}

BOOL NTAPI MouseSafetyOnDrawEnd(PPDEVOBJ ppdev, BOOL Wrote)
{
    cPointerOn++;
    ppdev->SafetyRemoveCount--;
    return TRUE;
}

ULONG DEVBMP_cConvertAllToDib(PPDEVOBJ ppdev)
{
    DRIVER_CALL();
    if (!bEvictable)
        return 1;
    cEvicted++;
    VidMemFree(ppdev->pDirectDraw->pvmList[0].lpHeap, Drv.fpHeld);
    Drv.fpHeld = 0;
    RemoveEntryList(&Dfb);
    return 0;
}

static VOID NTAPI AgpReference(PVOID Context) { HOST_CHECK(Context == &Agp); Agp.cReferences++; }
static VOID NTAPI AgpDereference(PVOID Context) { HOST_CHECK(Context == &Agp && Agp.cReferences > 0); Agp.cReferences--; }

static PHYSICAL_ADDRESS NTAPI AgpReservePhysical(PVOID Context, ULONG Pages, VIDEO_PORT_CACHE_TYPE Type, PVOID *Reservation)
{
    PHYSICAL_ADDRESS Address = { .QuadPart = APERTURE };

    HOST_CHECK(Context == &Agp && Agp.cReferences > 0 && Pages == AGP_PAGES && Type == VpWriteCombined);
    Agp.cReservations++;
    Agp.cReserved++;
    *Reservation = &Agp.cReservations;
    return Address;
}

static VOID NTAPI AgpReleasePhysical(PVOID Context, PVOID Reservation)
{
    HOST_CHECK(Context == &Agp && Reservation == &Agp.cReservations && Agp.cReservations > 0 && Agp.cReferences > 0);
    Agp.cReservations--;
}

static BOOLEAN NTAPI AgpCommitPhysical(PVOID Context, PVOID Reservation, ULONG Pages, ULONG Offset) { return !Agp.bNoCommit; }

static PVOID NTAPI AgpReserveVirtual(PVOID Context, HANDLE Process, PVOID Reservation, PVOID *View)
{
    ULONG i;

    HOST_CHECK(Context == &Agp && Process == NtCurrentProcess() && Reservation == &Agp.cReservations && Agp.cReservations > 0);
    *View = NULL;
    if (Agp.bNoView)
        return NULL;
    for (i = 0; Agp.ViewProcess[i] != NULL; i++)
        ;
    Agp.ViewProcess[i] = pCurrentProcess;
    Agp.cViews++;
    *View = &Agp.ViewProcess[i];
    return (PVOID)(ULONG_PTR)(pCurrentProcess == &ProcessA ? VIEW_A : VIEW_B);
}

static VOID NTAPI AgpReleaseVirtual(PVOID Context, PVOID View)
{
    HOST_CHECK(Context == &Agp && Agp.cReferences > 0 && *(PEPROCESS *)View != NULL);
    *(PEPROCESS *)View = NULL;
    Agp.cViews--;
    Agp.cUnmapped++;
}

DWORD APIENTRY EngDeviceIoControl(HANDLE hDevice, DWORD dwIoControlCode, LPVOID lpInBuffer, DWORD cjInBufferSize,
                                  LPVOID lpOutBuffer, DWORD cjOutBufferSize, LPDWORD lpBytesReturned)
{
    PWIN32K_AGP_SERVICES Services = lpOutBuffer;

    HOST_CHECK(hDevice == Pdev.hSpooler && dwIoControlCode == IOCTL_VIDEO_GET_WIN32K_AGP_SERVICES);
    HOST_CHECK(cjOutBufferSize == sizeof(*Services));
    *lpBytesReturned = 0;
    if (!Agp.bPresent)
        return ERROR_NOT_SUPPORTED;
    Services->Context = &Agp;
    Services->Reference = AgpReference;
    Services->Dereference = AgpDereference;
    Services->Agp.AgpReservePhysical = AgpReservePhysical;
    Services->Agp.AgpReleasePhysical = AgpReleasePhysical;
    Services->Agp.AgpCommitPhysical = AgpCommitPhysical;
    Services->Agp.AgpReserveVirtual = AgpReserveVirtual;
    Services->Agp.AgpReleaseVirtual = AgpReleaseVirtual;
    Services->Agp.AllocationLimit = 0x2000000;
    AgpReference(&Agp);
    *lpBytesReturned = sizeof(*Services);
    return ERROR_SUCCESS;
}

static DWORD APIENTRY HalMapMemory(PDD_MAPMEMORYDATA p)
{
    DRIVER_DD(p);
    if (p->bMap)
    {
        if (Drv.bMapFails)
        {
            p->fpProcess = 0;
            p->ddRVal = DD_OK;
            return DDHAL_DRIVER_HANDLED;
        }
        Drv.cMap++;
        p->fpProcess = 0x40000000;
    }
    else
    {
        HOST_CHECK(p->fpProcess == 0x40000000);
        Drv.cUnmap++;
    }
    p->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalCanCreate(PDD_CANCREATESURFACEDATA p)
{
    DRIVER_DD(p);
    p->ddRVal = p->bIsDifferentPixelFormat ? DDERR_INVALIDPIXELFORMAT : DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalCreate(PDD_CREATESURFACEDATA p)
{
    PDD_SURFACE_GLOBAL g = p->lplpSList[0]->lpGbl;

    DRIVER_DD(p);
    HOST_CHECK(p->dwSCnt == 1);
    Drv.cCreate++;
    switch (Drv.Placement)
    {
        case PlacePrivate:
            HOST_CHECK(p->lplpSList[0]->ddsCaps.dwCaps & DDSCAPS_PRIMARYSURFACE);
            HOST_CHECK(g->wWidth == 800 && g->wHeight == 600 && g->lPitch == PITCH && g->fpVidMem == 0);
            g->dwReserved1 = 0x5000;
            p->ddRVal = DD_OK;
            return DDHAL_DRIVER_HANDLED;
        case PlaceDriver:
            g->fpVidMem = p->lplpSList[0]->ddsCaps.dwCaps & DDSCAPS_PRIMARYSURFACE ? 0 : 0x700000;
            p->ddRVal = DD_OK;
            return DDHAL_DRIVER_HANDLED;
        case PlaceAgp:
            g->fpVidMem = HeapVidMemAllocAligned((LPVIDMEM)&Pdev.pDirectDraw->pvmList[1], 256, 16, NULL, &g->lPitch);
            p->ddRVal = DD_OK;
            return DDHAL_DRIVER_HANDLED;
        case PlaceFail:
            p->ddRVal = DDERR_OUTOFVIDEOMEMORY;
            return DDHAL_DRIVER_HANDLED;
        case PlaceUser:
            g->fpVidMem = DDHAL_PLEASEALLOC_USERMEM;
            g->dwUserMemSize = 5000;
            break;
        case PlaceBlock:
            g->fpVidMem = DDHAL_PLEASEALLOC_BLOCKSIZE;
            g->dwBlockSizeX = 512;
            g->dwBlockSizeY = 4;
            g->lPitch = 777;
            break;
    }
    p->ddRVal = DD_OK;
    return DDHAL_DRIVER_NOTHANDLED;
}

static DWORD APIENTRY HalWaitVb(PDD_WAITFORVERTICALBLANKDATA p)
{
    DRIVER_DD(p);
    p->bIsInVB = TRUE;
    p->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalDestroy(PDD_DESTROYSURFACEDATA p)
{
    DRIVER_DD(p);
    Drv.cDestroy++;
    if (Drv.Placement == PlacePrivate)
        HOST_CHECK(p->lpDDSurface->lpGbl->dwReserved1 == 0x5000);
    if (Drv.Placement == PlaceAgp)
        VidMemFree(Pdev.pDirectDraw->pvmList[1].lpHeap, p->lpDDSurface->lpGbl->fpHeapOffset);
    p->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalFlip(PDD_FLIPDATA p)
{
    DRIVER_DD(p);
    if (Drv.cStillDrawing)
    {
        Drv.cStillDrawing--;
        p->ddRVal = DDERR_WASSTILLDRAWING;
        return DDHAL_DRIVER_HANDLED;
    }
    Drv.cFlip++;
    Drv.pFlipTarget = p->lpSurfTarg;
    p->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalBlt(PDD_BLTDATA p)
{
    DRIVER_DD(p);
    HOST_CHECK(!p->IsClipped);
    HOST_CHECK(p->Blt == NULL);
    HOST_CHECK(p->prDestRects == NULL);
    HOST_CHECK(p->bltFX.lpDDSZBufferDest == NULL);
    Drv.cBlt++;
    Drv.dwBltFlags = p->dwFlags;
    Drv.dwBltData = p->lpDDDestSurface->lpGbl->dwReserved1;
    Drv.ckSrc = p->bltFX.ddckSrcColorkey;
    p->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalLock(PDD_LOCKDATA p)
{
    DRIVER_DD(p);
    Drv.cLock++;
    if (!Drv.bLockHandled)
        return DDHAL_DRIVER_NOTHANDLED;
    p->lpSurfData = (PVOID)(p->fpProcess + 0x1234);
    p->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalUnlock(PDD_UNLOCKDATA p)
{
    DRIVER_DD(p);
    Drv.cUnlock++;
    p->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalFree(PDD_FREEDRIVERMEMORYDATA p)
{
    DRIVER_DD(p);
    if (!Drv.cFreeable)
    {
        p->ddRVal = DDERR_OUTOFMEMORY;
        return DDHAL_DRIVER_HANDLED;
    }
    Drv.cFree++;
    if (--Drv.cFreeable == 0)
    {
        VidMemFree(Pdev.pDirectDraw->pvmList[0].lpHeap, Drv.fpHeld);
        Drv.fpHeld = 0;
    }
    p->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalExclusive(PDD_SETEXCLUSIVEMODEDATA p)
{
    DRIVER_DD(p);
    Drv.cExclusive += p->dwEnterExcl ? 1 : -1;
    p->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalToGdi(PDD_FLIPTOGDISURFACEDATA p)
{
    DRIVER_DD(p);
    Drv.cToGdi++;
    p->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalInfo(PDD_GETDRIVERINFODATA p)
{
    DRIVER_CALL();
    HOST_CHECK(p->dhpdev == Pdev.dhpdev);
    p->ddRVal = DDERR_CURRENTLYNOTAVAIL;
    if (IsEqualGUID(&p->guidInfo, &GUID_NTCallbacks))
    {
        DD_NTCALLBACKS nt = { sizeof(nt) };

        nt.dwFlags = DDHAL_NTCB32_FREEDRIVERMEMORY | DDHAL_NTCB32_SETEXCLUSIVEMODE | DDHAL_NTCB32_FLIPTOGDISURFACE;
        nt.FreeDriverMemory = HalFree;
        nt.SetExclusiveMode = HalExclusive;
        nt.FlipToGDISurface = HalToGdi;
        memcpy(p->lpvData, &nt, min(sizeof(nt), p->dwExpectedSize));
        p->dwActualSize = sizeof(nt);
        p->ddRVal = DD_OK;
    }
    else if (IsEqualGUID(&p->guidInfo, &GUID_UpdateNonLocalHeap))
    {
        HOST_CHECK(p->dwExpectedSize == sizeof(Drv.Heap));
        Drv.cHeapUpdates++;
        Drv.Heap = *(PDD_UPDATENONLOCALHEAPDATA)p->lpvData;
        ((PDD_UPDATENONLOCALHEAPDATA)p->lpvData)->ddRVal = Drv.bHeapRefused ? DDERR_GENERIC : DD_OK;
        p->dwActualSize = sizeof(Drv.Heap);
        p->ddRVal = DD_OK;
    }
    return DDHAL_DRIVER_HANDLED;
}

static BOOL APIENTRY HalEnable(DHPDEV dhpdev, DD_CALLBACKS *pc, DD_SURFACECALLBACKS *ps, DD_PALETTECALLBACKS *pp)
{
    DRIVER_CALL();
    if (Drv.bRefuseEnable)
        return FALSE;
    Drv.cEnable++;
    pc->dwFlags = DDHAL_CB32_MAPMEMORY | DDHAL_CB32_CANCREATESURFACE | DDHAL_CB32_CREATESURFACE | DDHAL_CB32_WAITFORVERTICALBLANK;
    pc->MapMemory = HalMapMemory;
    pc->CanCreateSurface = HalCanCreate;
    pc->CreateSurface = HalCreate;
    pc->WaitForVerticalBlank = HalWaitVb;
    ps->dwFlags = DDHAL_SURFCB32_DESTROYSURFACE | DDHAL_SURFCB32_FLIP | DDHAL_SURFCB32_BLT | DDHAL_SURFCB32_LOCK | DDHAL_SURFCB32_UNLOCK;
    ps->DestroySurface = HalDestroy;
    ps->Flip = HalFlip;
    ps->Blt = HalBlt;
    ps->Lock = HalLock;
    ps->Unlock = HalUnlock;
    return TRUE;
}

static VOID APIENTRY HalDisable(DHPDEV dhpdev)
{
    DRIVER_CALL();
    Drv.cDisable++;
}

static BOOL APIENTRY HalInfoQuery(DHPDEV dhpdev, DD_HALINFO *ph, DWORD *pcHeaps, VIDEOMEMORY *pvm, DWORD *pc4, DWORD *p4)
{
    ph->dwSize = sizeof(*ph);
    ph->dwFlags = DDHALINFO_GETDRIVERINFOSET;
    ph->GetDriverInfo = HalInfo;
    ph->ddCaps.dwCaps = DDCAPS_BLT | DDCAPS_3D;
    ph->lpD3DGlobalDriverData = (PVOID)0xdeadbeef;
    ph->vmiData.dwDisplayWidth = 800;
    ph->vmiData.dwDisplayHeight = 600;
    ph->vmiData.lDisplayPitch = PITCH;
    ph->vmiData.pvPrimary = (PVOID)0xdeadbeef;
    ph->vmiData.dwOffscreenAlign = 16;
    ph->vmiData.ddpfDisplay.dwSize = sizeof(DDPIXELFORMAT);
    ph->vmiData.ddpfDisplay.dwFlags = DDPF_RGB;
    ph->vmiData.ddpfDisplay.dwRGBBitCount = 32;
    ph->vmiData.ddpfDisplay.dwRBitMask = 0xff0000;
    ph->vmiData.ddpfDisplay.dwGBitMask = 0xff00;
    ph->vmiData.ddpfDisplay.dwBBitMask = 0xff;
    ph->ddCaps.dwCaps2 = DDCAPS2_NONLOCALVIDMEM | DDCAPS2_NONLOCALVIDMEMCAPS | DDCAPS2_WIDESURFACES;
    *pcHeaps = Drv.cAgpPages != 0 ? 2 : 1;
    *pc4 = 1;
    if (pvm && Drv.cAgpPages != 0)
    {
        pvm[1].dwFlags = VIDMEM_ISLINEAR | VIDMEM_ISNONLOCAL | VIDMEM_ISWC;
        pvm[1].fpEnd = Drv.cAgpPages * PAGE_SIZE - 1;
        pvm[1].ddsCaps.dwCaps = pvm[1].ddsCapsAlt.dwCaps = DDSCAPS_ZBUFFER | DDSCAPS_OVERLAY;
    }
    if (pvm)
    {
        pvm[0].dwFlags = VIDMEM_ISRECTANGULAR;
        pvm[0].fpStart = VISIBLE;
        pvm[0].fpEnd = 0;
        pvm[0].dwWidth = PITCH;
        pvm[0].lpHeap = NULL;
        pvm[0].dwHeight = HEAP_LINES;
    }
    if (p4)
        *p4 = 0x32595559;
    return TRUE;
}

static VOID StartWith(DWORD cAgpPages)
{
    RtlZeroMemory(&Pdev, sizeof(Pdev));
    RtlZeroMemory(&Drv, sizeof(Drv));
    RtlZeroMemory(&Agp, sizeof(Agp));
    Drv.cAgpPages = cAgpPages;
    Agp.bPresent = cAgpPages != 0;
    Pdev.hSpooler = (HANDLE)0x4321;
    cUnmappedViews = cDelays = cPointerOn = cPointerOff = cEvicted = bEvictable = cErrors = 0;
    Allocations = HostPoolAllocations - HostPoolFrees;
    Pdev.pldev = &Display;
    Pdev.dhpdev = (DHPDEV)0x1234;
    Pdev.cPdevRefs = 1;
    Pdev.hsemDevLock = (HSEMAPHORE)&DevLock;
    Pdev.pfn.GetDirectDrawInfo = HalInfoQuery;
    Pdev.pfn.EnableDirectDraw = HalEnable;
    Pdev.pfn.DisableDirectDraw = HalDisable;
    Pdev.Pointer.Exclude.right = -1;
    InitializeListHead(&Pdev.DeviceBitmapList);
    RtlZeroMemory(&Screen, sizeof(Screen));
    Screen.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_DC_TYPE;
    Screen.dclevel.plfnt = (PLFONT)&Font;
    Screen.dctype = DCTYPE_DIRECT;
    Screen.ppdev = &Pdev;
    DDRAW_vAttachDevice(&Pdev);
}

static VOID Start(VOID)
{
    StartWith(0);
}

static VOID Finish(const char *Case)
{
    BOOLEAN bIdle = Pdev.cPdevRefs == 1 && Drv.cEnable == Drv.cDisable && Drv.cExclusive == 0 && IsListEmpty(&gDdLocals);

    DDRAW_vDetachDevice(&Pdev);
    if (gpDdHandles)
        ExFreePoolWithTag(gpDdHandles, GDITAG_DDRAW);
    gpDdHandles = NULL;
    gcDdHandles = 0;
    HOST_CHECK_MSG(bIdle, "%s: refs %d, enabled %d, disabled %d, exclusive %d", Case, Pdev.cPdevRefs, Drv.cEnable, Drv.cDisable,
                   Drv.cExclusive);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Allocations, "%s: %d pool blocks left", Case,
                   (LONG)(HostPoolAllocations - HostPoolFrees) - Allocations);
    HOST_CHECK_MSG(cUserBlocks == 0 && cMemoryA == 0 && cMemoryB == 0, "%s: %d user blocks left", Case, cUserBlocks);
    HOST_CHECK_MSG(cErrors == 0, "%s: %d errors logged", Case, cErrors);
    HOST_CHECK_MSG(Agp.cReferences == 0 && Agp.cReservations == 0 && Agp.cViews == 0, "%s: AGP references %d, reservations %d, views %d",
                   Case, Agp.cReferences, Agp.cReservations, Agp.cViews);
    HOST_CHECK_MSG(cCritical == 0 && DevLock.Held == 0, "%s: critical region or device lock left held", Case);
    HOST_CHECK_MSG(Pdev.SafetyRemoveCount == 0, "%s: pointer left hidden", Case);
}

static HANDLE DoCreate(HANDLE hdd, HANDLE hOld, DWORD dwCaps, DWORD cx, DWORD cy)
{
    DD_CREATESURFACEDATA Data = { 0 };
    DDSURFACEDESC Desc = { 0 };
    DD_SURFACE_GLOBAL g = { 0 };
    DD_SURFACE_LOCAL l = { 0 };
    DD_SURFACE_MORE m = { 0 };
    HANDLE h = hOld, hNew = NULL;

    Data.dwSCnt = 1;
    Data.ddRVal = 0x55;
    g.wWidth = cx;
    g.wHeight = cy;
    l.ddsCaps.dwCaps = dwCaps;
    Desc.dwSize = sizeof(Desc);
    if (NtGdiDdCreateSurface(hdd, &h, &Desc, &g, &l, &m, &Data, &hNew) != DDHAL_DRIVER_HANDLED)
    {
        hrCreate = 0x77;
        return NULL;
    }
    hrCreate = Data.ddRVal;
    gblLast = g;
    dwLastCaps = l.ddsCaps.dwCaps;
    return hrCreate == DD_OK ? hNew : NULL;
}

static HRESULT DoBlt(HANDLE hDst, HANDLE hSrc, DWORD dwFlags, LONG r)
{
    DD_BLTDATA d;

    RtlZeroMemory(&d, sizeof(d));
    d.dwFlags = dwFlags;
    d.rDest.right = d.rSrc.right = r;
    d.rDest.bottom = d.rSrc.bottom = 8;
    d.prDestRects = (PVOID)0xbad;
    d.IsClipped = TRUE;
    d.Blt = (PVOID)0xbad;
    d.bltFX.lpDDSZBufferDest = (PVOID)0xbad;
    d.ddRVal = 0x55;
    return NtGdiDdBlt(hDst, hSrc, &d) == DDHAL_DRIVER_HANDLED ? d.ddRVal : 0x77;
}

static HRESULT DoFlip(HANDLE a, HANDLE b)
{
    DD_FLIPDATA d = { 0 };

    return NtGdiDdFlip(a, b, NULL, NULL, &d) == DDHAL_DRIVER_HANDLED ? d.ddRVal : 0x77;
}

static HRESULT DoLock(HANDLE h, const RECTL *prcl)
{
    DD_LOCKDATA d = { 0 };

    if (prcl)
    {
        d.bHasRect = TRUE;
        d.rArea = *prcl;
    }
    if (NtGdiDdLock(h, &d, NULL) != DDHAL_DRIVER_HANDLED)
        return 0x77;
    pvLocked = d.lpSurfData;
    return d.ddRVal;
}

static HRESULT DoUnlock(HANDLE h)
{
    DD_UNLOCKDATA d = { 0 };

    return NtGdiDdUnlock(h, &d) == DDHAL_DRIVER_HANDLED ? d.ddRVal : 0x77;
}

static VOID Lose(VOID)
{
    EngAcquireSemaphore(Pdev.hsemDevLock);
    DDRAW_vLoseSurfaces(&Pdev);
    EngReleaseSemaphore(Pdev.hsemDevLock);
}

static VOID TestWddm(VOID)
{
    Start();
    DDRAW_vDetachDevice(&Pdev);
    Pdev.pfn.GetDirectDrawInfo = NULL;
    DDRAW_vAttachDevice(&Pdev);
    HOST_CHECK_MSG(Pdev.pDirectDraw == NULL, "a WDDM display has no DirectDraw HAL");
    HOST_CHECK_MSG(NtGdiDdCreateDirectDrawObject((HDC)&Screen) == NULL, "user mode is refused a HAL object on a WDDM display");
    Lose();
    HOST_CHECK_MSG(!Drv.cEnable && !Drv.cDisable, "a mode change of a WDDM display never reaches DirectDraw callbacks");
    Finish("a WDDM display leaves nothing behind");
}

static VOID TestObjects(VOID)
{
    static const ULONG_PTR Bad[] = { 0, 1, 0xffff, 0x10000, 0xffffffff };
    HANDLE h, h2, hs, hStale;
    DC dcMeta;
    PDEVOBJ PdevMeta;
    ULONG n;

    Start();
    HOST_CHECK_MSG(!Drv.cEnable, "DirectDraw stays off until it is used");
    h = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    h2 = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    HOST_CHECK_MSG(h && h2 && h != h2 && Drv.cEnable == 1, "the first user enables DirectDraw once");
    hs = DoCreate(h, NULL, OFFSCREEN, 64, 64);
    HOST_CHECK_MSG(hs && !NtGdiDdDeleteDirectDrawObject(hs) && !NtGdiDdDeleteSurfaceObject(h), "a surface handle is not a DirectDraw handle");
    pCurrentProcess = &ProcessB;
    HOST_CHECK_MSG(!NtGdiDdDeleteDirectDrawObject(h) && !NtGdiDdDeleteSurfaceObject(hs) && DoLock(hs, NULL) == 0x77 &&
                   DoBlt(hs, NULL, DDBLT_COLORFILL, 8) == 0x77 && !DoCreate(h, NULL, OFFSCREEN, 8, 8),
                   "another process cannot use the handles");
    pCurrentProcess = &ProcessA;
    HOST_CHECK_MSG(DoBlt(hs, DoCreate(h2, NULL, OFFSCREEN, 64, 64), DDBLT_ROP, 8) == 0x77, "surfaces of two objects do not mix");
    hStale = hs;
    HOST_CHECK_MSG(NtGdiDdDeleteSurfaceObject(hs) && !NtGdiDdDeleteSurfaceObject(hs), "a surface is deleted once");
    hs = DoCreate(h, NULL, OFFSCREEN, 64, 64);
    HOST_CHECK_MSG(hs != hStale && !NtGdiDdDeleteSurfaceObject(hStale), "a reused slot refuses the old handle");
    for (n = 0; n < RTL_NUMBER_OF(Bad); n++)
        HOST_CHECK_MSG(!NtGdiDdDeleteDirectDrawObject((HANDLE)Bad[n]), "the invented handle %x is refused", (ULONG)Bad[n]);
    HOST_CHECK_MSG(NtGdiDdDeleteDirectDrawObject(h) && !Drv.cDisable, "one user of two keeps DirectDraw enabled");
    HOST_CHECK_MSG(NtGdiDdDeleteDirectDrawObject(h2) && Drv.cDisable == 1, "the last user disables DirectDraw");
    HOST_CHECK_MSG(!NtGdiDdDeleteSurfaceObject(hs), "a deleted object takes its surfaces along");

    PdevMeta = Pdev;
    PdevMeta.pldev = &Meta;
    dcMeta = Screen;
    dcMeta.ppdev = &PdevMeta;
    HOST_CHECK_MSG(!NtGdiDdCreateDirectDrawObject((HDC)&dcMeta), "the desktop of several displays has no object");
    Pdev.flFlags |= PDEV_DISABLED;
    HOST_CHECK_MSG(!NtGdiDdCreateDirectDrawObject((HDC)&Screen), "a disabled display has no object");
    Pdev.flFlags &= ~PDEV_DISABLED;
    Drv.bRefuseEnable = 1;
    HOST_CHECK_MSG(!NtGdiDdCreateDirectDrawObject((HDC)&Screen), "a driver may refuse DirectDraw");
    Drv.bRefuseEnable = 0;
    Finish("objects leave nothing behind");

    for (n = 0; n < 2; n++)
    {
        Start();
        HostPoolFailAfter = n;
        h = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
        HostPoolFailAfter = -1;
        HOST_CHECK_MSG(h == NULL, "allocation %u failing creates no object", n);
        Finish("a failed creation leaves nothing behind");
    }
}

static VOID TestQuery(VOID)
{
    HANDLE h;
    DD_HALINFO Hal;
    DWORD Flags[3], cHeaps = 0, c4 = 0, Four = 0;
    VIDEOMEMORY vm;
    DD_GETDRIVERINFODATA Info = { 0 };
    DD_NTCALLBACKS Nt;

    Start();
    h = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    HOST_CHECK_MSG(NtGdiDdQueryDirectDrawObject(h, &Hal, Flags, NULL, NULL, NULL, NULL, &cHeaps, &vm, &c4, &Four) &&
                   cHeaps == 1 && c4 == 1 && Four == 0x32595559 && Hal.vmiData.dwDisplayWidth == 800,
                   "the HAL describes itself");
    HOST_CHECK_MSG(!Hal.vmiData.pvPrimary && !Hal.GetDriverInfo && !Hal.lpD3DGlobalDriverData && !vm.lpHeap, "no kernel address is returned");
    HOST_CHECK_MSG(!(Hal.ddCaps.dwCaps & DDCAPS_3D) && (Hal.ddCaps.dwCaps & DDCAPS_BLT), "Direct3D is not offered on the HAL");
    HOST_CHECK_MSG(!NtGdiDdQueryDirectDrawObject(h, NULL, Flags, NULL, NULL, NULL, NULL, &cHeaps, NULL, &c4, NULL),
                   "a bad output pointer fails the query");
    Info.guidInfo = GUID_NTCallbacks;
    Info.lpvData = &Nt;
    Info.dwExpectedSize = sizeof(Nt);
    memset(&Nt, 0xcc, sizeof(Nt));
    HOST_CHECK_MSG(NtGdiDdGetDriverInfo(h, &Info) == DDHAL_DRIVER_HANDLED && Info.ddRVal == DD_OK && Nt.dwFlags &&
                   !Nt.FreeDriverMemory && !Nt.SetExclusiveMode && !Nt.FlipToGDISurface,
                   "callback queries return flags only");
    NtGdiDdDeleteDirectDrawObject(h);
    Finish("queries leave nothing behind");
}

static VOID TestPlacement(VOID)
{
    HANDLE h, hs, ah[4];
    ULONG n;
    DD_CREATESURFACEDATA Data = { 0 };
    DDSURFACEDESC Desc = { 0 };
    DD_SURFACE_GLOBAL g[2] = { { 0 } };
    DD_SURFACE_LOCAL l[2] = { { 0 } };
    DD_SURFACE_MORE m[2] = { { 0 } };
    HANDLE ahIn[2] = { 0 }, ahOut[2] = { 0 };

    Start();
    h = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    hs = DoCreate(h, NULL, DDSCAPS_PRIMARYSURFACE, 1, 1);
    HOST_CHECK_MSG(hs && gblLast.wWidth == 800 && gblLast.wHeight == 600 && gblLast.lPitch == PITCH && Drv.cCreate == 1,
                   "the primary is the visible screen, and the driver hears about it");
    NtGdiDdDeleteSurfaceObject(hs);
    HOST_CHECK_MSG(!Drv.cDestroy, "a primary the driver ignored is not destroyed by it");

    Drv.Placement = PlacePrivate;
    hs = DoCreate(h, NULL, DDSCAPS_PRIMARYSURFACE, 0, 0);
    HOST_CHECK_MSG(hs && gblLast.fpVidMem == 0 && gblLast.lPitch == PITCH && gblLast.dwReserved1 == 0,
                   "the driver's data on the primary stays in the kernel");
    HOST_CHECK_MSG(DoBlt(hs, NULL, DDBLT_COLORFILL, 8) == DD_OK && Drv.dwBltData == 0x5000, "the driver finds its data on the primary");
    NtGdiDdDeleteSurfaceObject(hs);
    HOST_CHECK_MSG(Drv.cDestroy == 1, "the driver may free its data on the primary");
    Drv.cDestroy = 0;

    Drv.Placement = PlaceFail;
    HOST_CHECK_MSG(!DoCreate(h, NULL, DDSCAPS_PRIMARYSURFACE, 0, 0) && hrCreate == DDERR_OUTOFVIDEOMEMORY && !Drv.cDestroy,
                   "the driver may refuse the primary");
    Drv.Placement = PlaceBlock;
    hs = DoCreate(h, NULL, DDSCAPS_PRIMARYSURFACE, 0, 0);
    HOST_CHECK_MSG(hs && gblLast.fpVidMem == 0 && gblLast.lPitch == PITCH, "the primary is never placed in a heap");
    NtGdiDdDeleteSurfaceObject(hs);
    HOST_CHECK_MSG(!Drv.cDestroy, "a primary the driver did not handle is not destroyed by it");
    Drv.Placement = 0;
    Drv.cCreate = 0;

    hs = DoCreate(h, NULL, OFFSCREEN, 100, 10);
    HOST_CHECK_MSG(hs && gblLast.fpVidMem >= VISIBLE && gblLast.fpVidMem + 10 * PITCH <= VISIBLE + HEAP_LINES * PITCH && gblLast.lPitch == PITCH,
                   "the runtime places a surface in a heap");
    HOST_CHECK_MSG(gblLast.lpVidMemHeap == NULL, "the heap address is not returned");
    NtGdiDdDeleteSurfaceObject(hs);
    HOST_CHECK_MSG(Drv.cCreate == 1 && !Drv.cDestroy, "a surface the driver ignored is not destroyed by it");

    Drv.Placement = PlaceDriver;
    hs = DoCreate(h, NULL, OFFSCREEN, 100, 10);
    HOST_CHECK_MSG(hs && gblLast.fpVidMem == 0x700000, "the driver may place a surface");
    NtGdiDdDeleteSurfaceObject(hs);
    HOST_CHECK_MSG(Drv.cDestroy == 1, "the driver destroys what it placed");

    Drv.Placement = PlaceUser;
    hs = DoCreate(h, NULL, OFFSCREEN, 100, 10);
    HOST_CHECK_MSG(hs && cUserBlocks == 1, "the driver may ask for user memory");
    HOST_CHECK_MSG(DoLock(hs, NULL) == DD_OK && pvLocked == (PVOID)gblLast.fpVidMem && DoUnlock(hs) == DD_OK,
                   "user memory is locked at its own address");
    NtGdiDdDeleteSurfaceObject(hs);
    HOST_CHECK_MSG(!cUserBlocks && Drv.cDestroy == 2, "user memory is freed and the driver told");
    bUserMemoryFails = 1;
    HOST_CHECK_MSG(!DoCreate(h, NULL, OFFSCREEN, 100, 10) && hrCreate == DDERR_OUTOFMEMORY && Drv.cDestroy == 3,
                   "missing user memory fails the surface");
    bUserMemoryFails = 0;

    Drv.Placement = PlaceBlock;
    hs = DoCreate(h, NULL, OFFSCREEN, 100, 10);
    HOST_CHECK_MSG(hs && gblLast.lPitch == 777, "the driver may choose the block size and pitch");
    NtGdiDdDeleteSurfaceObject(hs);
    Drv.Placement = PlaceFail;
    HOST_CHECK_MSG(!DoCreate(h, NULL, OFFSCREEN, 100, 10) && hrCreate == DDERR_OUTOFVIDEOMEMORY, "a driver error fails the surface");
    Drv.Placement = PlaceRuntime;

    HOST_CHECK_MSG(!DoCreate(h, NULL, DDSCAPS_SYSTEMMEMORY, 8, 8) && hrCreate == DDERR_UNSUPPORTED, "system memory stays in user mode");
    hs = DoCreate(h, NULL, OFFSCREEN | DDSCAPS_3DDEVICE, 8, 8);
    HOST_CHECK_MSG(hs && gblLast.fpVidMem >= VISIBLE, "a render target is placed in video memory");
    NtGdiDdDeleteSurfaceObject(hs);
    HOST_CHECK_MSG(!DoCreate(h, NULL, OFFSCREEN, 0, 8) && hrCreate == DDERR_INVALIDPARAMS, "an empty surface is refused");
    HOST_CHECK_MSG(!DoCreate(h, NULL, OFFSCREEN, 0xffffffff, 0xffffffff) && hrCreate == DDERR_INVALIDPARAMS, "a huge surface is refused");

    Data.dwSCnt = 2;
    Desc.dwSize = sizeof(Desc);
    l[0].ddsCaps.dwCaps = l[1].ddsCaps.dwCaps = OFFSCREEN;
    g[0].wWidth = 64;
    g[0].wHeight = 64;
    g[1].wWidth = 64;
    g[1].wHeight = HEAP_LINES + 1;
    HOST_CHECK_MSG(NtGdiDdCreateSurface(h, ahIn, &Desc, g, l, m, &Data, ahOut) == DDHAL_DRIVER_HANDLED &&
                   Data.ddRVal == DDERR_OUTOFVIDEOMEMORY && !ahOut[0] && !ahOut[1],
                   "a chain that does not fit fails");
    hs = DoCreate(h, NULL, OFFSCREEN, PITCH / 4, HEAP_LINES);
    HOST_CHECK_MSG(hs != NULL, "a failed chain gives its memory back");
    HOST_CHECK_MSG(!DoCreate(h, NULL, OFFSCREEN, 8, 8) && hrCreate == DDERR_OUTOFVIDEOMEMORY, "a full heap is reported");
    NtGdiDdDeleteSurfaceObject(hs);

    Data.dwSCnt = 0;
    HOST_CHECK_MSG(NtGdiDdCreateSurface(h, ahIn, &Desc, g, l, m, &Data, ahOut) == DDHAL_DRIVER_NOTHANDLED, "an empty chain is refused");
    Data.dwSCnt = 0xffffffff;
    HOST_CHECK_MSG(NtGdiDdCreateSurface(h, ahIn, &Desc, g, l, m, &Data, ahOut) == DDHAL_DRIVER_NOTHANDLED, "an endless chain is refused");

    Drv.fpHeld = VIDMEM_fpAllocate(Pdev.pDirectDraw->pvmList[0].lpHeap, PITCH, HEAP_LINES, NULL, NULL, NULL);
    Drv.cFreeable = 3;
    hs = DoCreate(h, NULL, OFFSCREEN, 64, 64);
    HOST_CHECK_MSG(hs && Drv.cFree == 3, "the driver frees its memory until the surface fits");
    NtGdiDdDeleteSurfaceObject(hs);
    Drv.fpHeld = VIDMEM_fpAllocate(Pdev.pDirectDraw->pvmList[0].lpHeap, PITCH, HEAP_LINES, NULL, NULL, NULL);
    InsertTailList(&Pdev.DeviceBitmapList, &Dfb);
    bEvictable = 1;
    hs = DoCreate(h, NULL, OFFSCREEN, 64, 64);
    HOST_CHECK_MSG(hs && cEvicted == 1, "device bitmaps make room for DirectDraw");
    NtGdiDdDeleteSurfaceObject(hs);

    for (n = 0; n < 8; n++)
    {
        HostPoolFailAfter = n;
        hs = DoCreate(h, NULL, OFFSCREEN, 64, 64);
        HostPoolFailAfter = -1;
        if (hs)
            NtGdiDdDeleteSurfaceObject(hs);
    }
    for (n = 0; n < 4; n++)
        ah[n] = DoCreate(h, NULL, OFFSCREEN, 64, 16);
    HOST_CHECK_MSG(ah[0] && ah[1] && ah[2] && ah[3], "surfaces do not share memory");
    HOST_CHECK_MSG(NtGdiDdAttachSurface(ah[0], ah[1]) && NtGdiDdAttachSurface(ah[0], ah[1]) && NtGdiDdAttachSurface(ah[2], ah[0]) &&
                   !NtGdiDdAttachSurface(ah[0], ah[0]),
                   "surfaces attach once");
    HOST_CHECK_MSG(NtGdiDdUnattachSurface(ah[0], ah[1]) == STATUS_SUCCESS && NtGdiDdUnattachSurface(ah[0], NULL) == STATUS_INVALID_HANDLE,
                   "surfaces detach");
    NtGdiDdDeleteDirectDrawObject(h);
    Finish("placement leaves nothing behind");
}

static VOID TestDrawing(VOID)
{
    HANDLE h, hp, ha, hb;
    DD_SETCOLORKEYDATA Key = { 0 };
    DD_WAITFORVERTICALBLANKDATA Vb = { 0 };
    RECTL rcl = { 10, 2, 20, 4 }, rclBad = { 60, 0, 65, 4 };

    Start();
    h = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    hp = DoCreate(h, NULL, DDSCAPS_PRIMARYSURFACE, 0, 0);
    ha = DoCreate(h, NULL, OFFSCREEN, 64, 16);
    hb = DoCreate(h, NULL, OFFSCREEN, 64, 16);
    HOST_CHECK_MSG(DoBlt(ha, NULL, DDBLT_COLORFILL, 64) == DD_OK && Drv.cBlt == 1, "the driver fills");
    HOST_CHECK_MSG(DoBlt(hb, ha, DDBLT_ROP, 64) == DD_OK && Drv.cBlt == 2, "the driver copies");
    HOST_CHECK_MSG(DoBlt(ha, NULL, DDBLT_COLORFILL, 65) == DDERR_INVALIDRECT && DoBlt(hp, ha, DDBLT_ROP, 65) == DDERR_INVALIDRECT &&
                   DoBlt(ha, NULL, DDBLT_COLORFILL, 0) == DDERR_INVALIDRECT && Drv.cBlt == 2,
                   "a rectangle outside the surface is refused");
    HOST_CHECK_MSG(DoBlt(ha, NULL, DDBLT_ROP, 8) == 0x77 && Drv.cBlt == 2, "a copy needs a source");
    HOST_CHECK_MSG(DoBlt(ha, NULL, DDBLT_COLORFILL | DDBLT_ROTATIONANGLE, 8) == 0x77 && Drv.cBlt == 2, "unknown flags are refused");
    Key.dwFlags = DDCKEY_SRCBLT;
    Key.ckNew.dwColorSpaceLowValue = Key.ckNew.dwColorSpaceHighValue = 0xff00ff;
    NtGdiDdSetColorKey(ha, &Key);
    HOST_CHECK_MSG(DoBlt(hb, ha, DDBLT_ROP | DDBLT_KEYSRC, 8) == DD_OK &&
                   (Drv.dwBltFlags & (DDBLT_KEYSRC | DDBLT_KEYSRCOVERRIDE)) == DDBLT_KEYSRCOVERRIDE &&
                   Drv.ckSrc.dwColorSpaceLowValue == 0xff00ff,
                   "the surface color key reaches the driver as an override");

    HOST_CHECK_MSG(DoLock(ha, NULL) == DD_OK && DoLock(hb, &rcl) == DD_OK && Drv.cMap == 1, "a lock maps video memory once");
    HOST_CHECK_MSG((FLATPTR)pvLocked == 0x40000000 + (FLATPTR)VISIBLE + gblLast.fpVidMem - VISIBLE + 2 * PITCH + 40,
                   "a locked rectangle points at its first pixel");
    HOST_CHECK_MSG(DoLock(ha, &rclBad) == DDERR_INVALIDRECT, "a lock outside the surface is refused");
    HOST_CHECK_MSG(DoUnlock(ha) == DD_OK && DoUnlock(hb) == DD_OK && DoUnlock(hb) == DDERR_NOTLOCKED && Drv.cUnlock == 2, "locks are counted");
    Drv.bLockHandled = 1;
    HOST_CHECK_MSG(DoLock(ha, NULL) == DD_OK && pvLocked == (PVOID)0x40001234 && DoUnlock(ha) == DD_OK, "the driver may return its own pointer");
    Drv.bLockHandled = 0;

    Pdev.flFlags |= PDEV_SOFTWARE_POINTER;
    Pdev.Pointer.Exclude.right = 32;
    DoBlt(ha, NULL, DDBLT_COLORFILL, 8);
    HOST_CHECK_MSG(cPointerOff == 0, "off-screen drawing keeps the pointer");
    DoBlt(hp, NULL, DDBLT_COLORFILL, 8);
    HOST_CHECK_MSG(cPointerOff == 1 && cPointerOn == 1, "drawing on the screen hides a software pointer");
    DoLock(hp, NULL);
    HOST_CHECK_MSG(cPointerOff == 2 && cPointerOn == 1 && DoUnlock(hp) == DD_OK && cPointerOn == 2, "a locked screen hides the pointer until the unlock");
    Vb.dwFlags = DDWAITVB_BLOCKBEGIN;
    HOST_CHECK_MSG(NtGdiDdWaitForVerticalBlank(h, &Vb) == DDHAL_DRIVER_HANDLED && Vb.bIsInVB, "the driver waits for the blank");
    Vb.dwFlags = 0x40;
    HOST_CHECK_MSG(NtGdiDdWaitForVerticalBlank(h, &Vb) == DDHAL_DRIVER_NOTHANDLED, "an unknown wait is refused");
    DoLock(hp, NULL);
    DoLock(ha, NULL);
    NtGdiDdDeleteDirectDrawObject(h);
    HOST_CHECK_MSG(Drv.cLock == Drv.cUnlock && Drv.cMap == Drv.cUnmap && cPointerOff == cPointerOn, "deletion unlocks and unmaps");
    Finish("drawing leaves nothing behind");
}

static HANDLE Chain(HANDLE *ph, HANDLE *phBack)
{
    HANDLE h = NtGdiDdCreateDirectDrawObject((HDC)&Screen);

    *ph = DoCreate(h, NULL, DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP, 0, 0);
    *phBack = DoCreate(h, NULL, OFFSCREEN | DDSCAPS_BACKBUFFER, 800, 600);
    return h;
}

static VOID TestFlip(VOID)
{
    HANDLE h, hp, hb, hSmall;

    Start();
    Drv.Placement = PlaceDriver;
    h = Chain(&hp, &hb);
    hSmall = DoCreate(h, NULL, OFFSCREEN, 64, 16);
    HOST_CHECK_MSG(DoFlip(hp, hSmall) == DDERR_INVALIDPARAMS && DoFlip(hp, hp) == 0x77 && !Drv.cFlip, "a flip needs equal surfaces");
    HOST_CHECK_MSG(DoFlip(hp, hb) == DD_OK && Drv.cFlip == 1, "the driver flips");
    HOST_CHECK_MSG(Pdev.pDirectDraw->pVisible && Drv.pFlipTarget == &Pdev.pDirectDraw->pVisible->ddLocal, "the back buffer is on screen");
    HOST_CHECK_MSG(DoFlip(hb, hp) == DD_OK && !Pdev.pDirectDraw->pVisible, "flipping back shows the desktop");
    Drv.cStillDrawing = 1;
    HOST_CHECK_MSG(DoFlip(hp, hb) == DDERR_WASSTILLDRAWING && !Pdev.pDirectDraw->pVisible, "a busy flip changes nothing");
    DoFlip(hp, hb);
    Drv.cStillDrawing = 2;
    HOST_CHECK_MSG(NtGdiDdDeleteSurfaceObject(hb) && !Pdev.pDirectDraw->pVisible && cDelays == 2 && Drv.cToGdi == 1,
                   "deleting the visible surface returns to the desktop");
    hb = DoCreate(h, NULL, OFFSCREEN | DDSCAPS_BACKBUFFER, 800, 600);
    DoFlip(hp, hb);
    HOST_CHECK_MSG(NtGdiDdDeleteSurfaceObject(hp) && !Pdev.pDirectDraw->pVisible, "deleting the primary returns to the desktop first");
    NtGdiDdDeleteDirectDrawObject(h);
    Finish("flips leave nothing behind");

    Start();
    Drv.Placement = PlaceDriver;
    Chain(&hp, &hb);
    DoFlip(hp, hb);
    DDRAW_vCleanupProcess();
    HOST_CHECK_MSG(Drv.cToGdi == 1 && Drv.cFlip == 2, "process exit returns to the desktop");
    Finish("process exit leaves nothing behind");
}

static VOID TestLoss(VOID)
{
    HANDLE h, hp, ha;
    BOOL bNew = 5;
    DD_SETEXCLUSIVEMODEDATA Excl = { 0 };

    Start();
    h = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    hp = DoCreate(h, NULL, DDSCAPS_PRIMARYSURFACE, 0, 0);
    ha = DoCreate(h, NULL, OFFSCREEN, 64, 16);
    Excl.dwEnterExcl = TRUE;
    NtGdiDdSetExclusiveMode(h, &Excl);
    HOST_CHECK_MSG(Drv.cExclusive == 1, "the driver hears about exclusive mode");
    DoLock(ha, NULL);
    pCurrentProcess = &ProcessB;
    Lose();
    pCurrentProcess = &ProcessA;
    HOST_CHECK_MSG(Drv.cDisable == 1 && Drv.cExclusive == 0 && Drv.cUnlock == 1, "a mode change disables DirectDraw");
    HOST_CHECK_MSG(!cUnmappedViews && !Drv.cUnmap, "the view of video memory outlives the mode change");
    HOST_CHECK_MSG(DoBlt(ha, NULL, DDBLT_COLORFILL, 8) == DDERR_SURFACELOST && DoLock(hp, NULL) == DDERR_SURFACELOST &&
                   DoFlip(hp, ha) == DDERR_SURFACELOST && !DoCreate(h, NULL, OFFSCREEN, 8, 8) && hrCreate == DDERR_SURFACELOST && !Drv.cBlt,
                   "lost surfaces say so");
    Pdev.flFlags |= PDEV_DISABLED;
    HOST_CHECK_MSG(!NtGdiDdReenableDirectDrawObject(h, &bNew), "a disabled display does not recover");
    Pdev.flFlags &= ~PDEV_DISABLED;
    HOST_CHECK_MSG(NtGdiDdReenableDirectDrawObject(h, &bNew) && bNew == TRUE && Drv.cEnable == 2, "the object recovers in the new mode");
    HOST_CHECK_MSG(!cUnmappedViews, "an outstanding lock keeps the old view");
    HOST_CHECK_MSG(DoBlt(ha, NULL, DDBLT_COLORFILL, 8) == DDERR_SURFACELOST, "a surface stays lost until it is created again");
    HOST_CHECK_MSG(DoUnlock(ha) == DDERR_SURFACELOST && DoUnlock(ha) == DDERR_NOTLOCKED, "the old lock can still be released");
    HOST_CHECK_MSG(NtGdiDdReenableDirectDrawObject(h, &bNew) && bNew == FALSE, "an active object has no new mode");
    HOST_CHECK_MSG(DoCreate(h, ha, OFFSCREEN, 64, 16) == ha && DoBlt(ha, NULL, DDBLT_COLORFILL, 8) == DD_OK,
                   "a lost surface keeps its handle when it is restored");
    HOST_CHECK_MSG(!DoCreate(h, ha, OFFSCREEN, 64, 16) && hrCreate == DDERR_INVALIDPARAMS && DoBlt(ha, NULL, DDBLT_COLORFILL, 8) == DD_OK,
                   "a live surface is not placed twice");
    DoLock(ha, NULL);
    DoUnlock(ha);
    Lose();
    Lose();
    HOST_CHECK_MSG(Drv.cDisable == 2, "the second loss is idempotent");
    NtGdiDdDeleteDirectDrawObject(h);
    HOST_CHECK_MSG(cUnmappedViews == 1, "deletion removes the old view");
    Finish("a lost object leaves nothing behind");

    Start();
    Drv.bMapFails = 1;
    h = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    ha = DoCreate(h, NULL, OFFSCREEN, 64, 16);
    HOST_CHECK_MSG(DoLock(ha, NULL) == DDERR_GENERIC && pvLocked == NULL && !Drv.cLock, "an unmapped lock fails");
    cErrors = 0;
    DDRAW_vCleanupProcess();
    Finish("a failed mapping leaves nothing behind");
}

static VOID GetMemory(HANDLE h, DWORD dwCaps, PDWORD pcjTotal, PDWORD pcjFree)
{
    DD_GETAVAILDRIVERMEMORYDATA Data = { 0 };

    Data.DDSCaps.dwCaps = dwCaps;
    HOST_CHECK(NtGdiDdGetAvailDriverMemory(h, &Data) == DDHAL_DRIVER_HANDLED && Data.ddRVal == DD_OK);
    *pcjTotal = Data.dwTotal;
    *pcjFree = Data.dwFree;
}

static DWORD QueryCaps2(HANDLE h)
{
    DD_HALINFO Hal;
    DWORD Flags[3], cHeaps, c4;

    HOST_CHECK(NtGdiDdQueryDirectDrawObject(h, &Hal, Flags, NULL, NULL, NULL, NULL, &cHeaps, NULL, &c4, NULL));
    return Hal.ddCaps.dwCaps2;
}

static VOID TestNoAgp(VOID)
{
    HANDLE h;

    Start();
    h = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    HOST_CHECK_MSG(!DoCreate(h, NULL, AGP_TEXTURE, 64, 16) && hrCreate == DDERR_NONONLOCALVIDMEM, "a display without AGP heap refuses AGP surfaces");
    HOST_CHECK_MSG(QueryCaps2(h) == DDCAPS2_WIDESURFACES, "a display without AGP heap does not offer nonlocal memory");
    NtGdiDdDeleteDirectDrawObject(h);
    Finish("a driver without AGP heap");

    StartWith(AGP_PAGES);
    Agp.bPresent = FALSE;
    h = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    HOST_CHECK_MSG(h && !Drv.cHeapUpdates && QueryCaps2(h) == DDCAPS2_WIDESURFACES, "without AGP services DirectDraw works as before");
    HOST_CHECK_MSG(!DoCreate(h, NULL, AGP_TEXTURE, 64, 16) && hrCreate == DDERR_NONONLOCALVIDMEM, "and refuses AGP surfaces");
    NtGdiDdDeleteDirectDrawObject(h);
    Finish("a system without AGP");

    StartWith(AGP_PAGES);
    Drv.bHeapRefused = TRUE;
    h = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    HOST_CHECK_MSG(h && Drv.cHeapUpdates == 1 && !Agp.cReservations && !Agp.cReferences, "a heap the driver refuses is given back");
    HOST_CHECK_MSG(!DoCreate(h, NULL, AGP_TEXTURE, 64, 16) && hrCreate == DDERR_NONONLOCALVIDMEM, "a refused heap holds no surfaces");
    NtGdiDdDeleteDirectDrawObject(h);
    Finish("a refused heap");
}

static VOID TestAgpPlacement(VOID)
{
    HANDLE h, h2, hs, ht;
    DWORD cjTotal, cjFree, cjLocal, cjLocalFree;
    RECTL rcl = { 4, 2, 8, 4 };

    StartWith(AGP_PAGES);
    HOST_CHECK_MSG(!Agp.cReserved && !Agp.cReferences, "an idle display reserves no aperture");
    h = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    HOST_CHECK_MSG(Agp.cReservations == 1 && Drv.cHeapUpdates == 1, "the first DirectDraw object reserves the heap");
    HOST_CHECK_MSG(Drv.Heap.lpDD->dhpdev == Pdev.dhpdev && Drv.Heap.dwHeap == 1 && Drv.Heap.fpGARTLin == APERTURE &&
                   Drv.Heap.fpGARTDev == APERTURE && Drv.Heap.ulPolicyMaxBytes == 0x2000000, "the driver learns where its heap lies");
    HOST_CHECK_MSG(QueryCaps2(h) == (DDCAPS2_WIDESURFACES | DDCAPS2_NONLOCALVIDMEM | DDCAPS2_NONLOCALVIDMEMCAPS), "nonlocal memory is offered");
    h2 = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    HOST_CHECK_MSG(Agp.cReserved == 1 && Drv.cHeapUpdates == 1, "the second object shares it");
    NtGdiDdDeleteDirectDrawObject(h2);
    HOST_CHECK_MSG(Agp.cReservations == 1, "and leaves it to the first");

    hs = DoCreate(h, NULL, AGP_TEXTURE, 64, 16);
    HOST_CHECK_MSG(hs && gblLast.fpHeapOffset == APERTURE && gblLast.fpVidMem == VIEW_A && gblLast.lPitch == 256,
                   "an AGP surface lies in the AGP heap and in the view of its process");
    HOST_CHECK_MSG((dwLastCaps & AGP_TEXTURE) == AGP_TEXTURE && !(dwLastCaps & DDSCAPS_LOCALVIDMEM), "an AGP surface is nonlocal");
    HOST_CHECK_MSG(DoLock(hs, NULL) == DD_OK && pvLocked == (PVOID)VIEW_A && DoUnlock(hs) == DD_OK, "it is locked in the view");
    HOST_CHECK_MSG(DoLock(hs, &rcl) == DD_OK && pvLocked == (PVOID)(VIEW_A + 2 * 256 + 4 * 4) && DoUnlock(hs) == DD_OK, "at the asked place");
    ht = DoCreate(h, NULL, AGP_TEXTURE, 64, 16);
    HOST_CHECK_MSG(ht && gblLast.fpHeapOffset == APERTURE + 16 * 256 && gblLast.fpVidMem == VIEW_A + 16 * 256 && Agp.cViews == 1,
                   "one view serves all surfaces of a process");
    GetMemory(h, DDSCAPS_VIDEOMEMORY | DDSCAPS_NONLOCALVIDMEM, &cjTotal, &cjFree);
    HOST_CHECK_MSG(cjTotal == AGP_PAGES * PAGE_SIZE && cjFree == cjTotal - 2 * 16 * 256, "nonlocal memory is counted");
    GetMemory(h, DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM, &cjLocal, &cjLocalFree);
    HOST_CHECK_MSG(cjLocal == HEAP_LINES * PITCH && cjLocalFree == cjLocal, "local memory is counted");
    GetMemory(h, DDSCAPS_VIDEOMEMORY, &cjTotal, &cjFree);
    HOST_CHECK_MSG(cjTotal == cjLocal + AGP_PAGES * PAGE_SIZE, "video memory is the sum of both");
    GetMemory(h, DDSCAPS_ZBUFFER, &cjTotal, &cjFree);
    HOST_CHECK_MSG(cjTotal == cjLocal, "a heap counts only for what it holds");
    NtGdiDdDeleteSurfaceObject(ht);
    NtGdiDdDeleteSurfaceObject(hs);

    HOST_CHECK_MSG(!DoCreate(h, NULL, AGP_TEXTURE | DDSCAPS_LOCALVIDMEM, 64, 16) && hrCreate == DDERR_INVALIDCAPS, "a surface is local or not");
    HOST_CHECK_MSG(!DoCreate(h, NULL, AGP_TEXTURE | DDSCAPS_ZBUFFER, 64, 16) && hrCreate == DDERR_OUTOFVIDEOMEMORY, "a forbidden surface does not move to local memory");
    HOST_CHECK_MSG(!DoCreate(h, NULL, AGP_TEXTURE, 512, 256) && hrCreate == DDERR_OUTOFVIDEOMEMORY, "nor does one that does not fit");
    HOST_CHECK_MSG(!DoCreate(h, NULL, OFFSCREEN, 800, HEAP_LINES + 1) && hrCreate == DDERR_OUTOFVIDEOMEMORY, "a local surface does not move to AGP memory");
    hs = DoCreate(h, NULL, OFFSCREEN, 64, 16);
    HOST_CHECK_MSG(hs && gblLast.fpVidMem >= VISIBLE && gblLast.fpVidMem < APERTURE && (dwLastCaps & DDSCAPS_LOCALVIDMEM) &&
                   !(dwLastCaps & DDSCAPS_NONLOCALVIDMEM), "a surface is local unless asked otherwise");
    NtGdiDdDeleteSurfaceObject(hs);
    Agp.bNoCommit = TRUE;
    HOST_CHECK_MSG(!DoCreate(h, NULL, AGP_TEXTURE, 128, 256) && hrCreate == DDERR_OUTOFVIDEOMEMORY, "a surface without pages fails");
    Agp.bNoCommit = FALSE;

    Drv.Placement = PlaceAgp;
    hs = DoCreate(h, NULL, AGP_TEXTURE, 64, 16);
    HOST_CHECK_MSG(hs && gblLast.fpHeapOffset == APERTURE && gblLast.fpVidMem == VIEW_A, "the driver may place an AGP surface");
    HOST_CHECK_MSG(DoLock(hs, NULL) == DD_OK && pvLocked == (PVOID)VIEW_A && DoUnlock(hs) == DD_OK, "which is locked in the view too");
    NtGdiDdDeleteSurfaceObject(hs);
    GetMemory(h, DDSCAPS_VIDEOMEMORY | DDSCAPS_NONLOCALVIDMEM, &cjTotal, &cjFree);
    HOST_CHECK_MSG(cjFree == cjTotal, "the driver frees what it placed");
    Drv.Placement = PlaceRuntime;

    pCurrentProcess = &ProcessB;
    h2 = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    ht = DoCreate(h2, NULL, AGP_TEXTURE, 64, 16);
    HOST_CHECK_MSG(ht && gblLast.fpVidMem == VIEW_B && Agp.cViews == 2, "another process has its own view");
    NtGdiDdDeleteDirectDrawObject(h2);
    HOST_CHECK_MSG(Agp.cViews == 1 && Agp.ViewProcess[0] == &ProcessA && Agp.cReservations == 1, "which goes with it");
    pCurrentProcess = &ProcessA;
    NtGdiDdDeleteDirectDrawObject(h);
    HOST_CHECK_MSG(!Agp.cReservations && !Agp.cReferences, "the last object gives the aperture back");
    h = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    HOST_CHECK_MSG(h && Agp.cReserved == 2 && Drv.cHeapUpdates == 2 && DoCreate(h, NULL, AGP_TEXTURE, 64, 16), "and the next one reserves it again");
    NtGdiDdDeleteDirectDrawObject(h);
    Finish("AGP surfaces");

    StartWith(AGP_PAGES);
    h = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    Agp.bNoView = TRUE;
    HOST_CHECK_MSG(!DoCreate(h, NULL, AGP_TEXTURE, 64, 16) && hrCreate == DDERR_OUTOFMEMORY, "a surface without view fails");
    Drv.Placement = PlaceAgp;
    HOST_CHECK_MSG(!DoCreate(h, NULL, AGP_TEXTURE, 64, 16) && hrCreate == DDERR_OUTOFMEMORY && Drv.cDestroy == 1, "also one the driver placed");
    Drv.Placement = PlaceRuntime;
    GetMemory(h, DDSCAPS_VIDEOMEMORY | DDSCAPS_NONLOCALVIDMEM, &cjTotal, &cjFree);
    HOST_CHECK_MSG(cjFree == cjTotal, "and leaves the heap empty");
    NtGdiDdDeleteDirectDrawObject(h);
    Finish("a failed view");
}

static VOID TestAgpLoss(VOID)
{
    HANDLE h, hs;
    BOOL bNew;

    StartWith(AGP_PAGES);
    h = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    hs = DoCreate(h, NULL, AGP_TEXTURE, 64, 16);
    DoLock(hs, NULL);
    pCurrentProcess = &ProcessB;
    Lose();
    pCurrentProcess = &ProcessA;
    HOST_CHECK_MSG(!Agp.cReservations && Agp.cViews == 1 && !Agp.cUnmapped, "a mode change frees the heap and keeps the view");
    HOST_CHECK_MSG(DoLock(hs, NULL) == DDERR_SURFACELOST, "the AGP surface is lost");
    HOST_CHECK_MSG(NtGdiDdReenableDirectDrawObject(h, &bNew) && bNew && Agp.cReservations == 1 && Agp.cViews == 1, "a lock keeps the old view");
    HOST_CHECK_MSG(DoUnlock(hs) == DDERR_SURFACELOST, "the old lock is released");
    HOST_CHECK_MSG(DoCreate(h, hs, AGP_TEXTURE, 64, 16) == hs && Agp.cViews == 2 && DoLock(hs, NULL) == DD_OK && DoUnlock(hs) == DD_OK,
                   "a restored surface gets a new view");
    Lose();
    HOST_CHECK_MSG(NtGdiDdReenableDirectDrawObject(h, &bNew) && Agp.cViews == 0, "without locks the old views go at once");
    Lose();
    NtGdiDdDeleteDirectDrawObject(h);
    Finish("lost AGP surfaces");
}

static VOID TestKernelLock(VOID)
{
    HANDLE h, hs;
    PDD_SURFACE_LOCAL pl;

    Start();
    h = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    hs = DoCreate(h, NULL, OFFSCREEN, 64, 16);
    pl = EngLockDirectDrawSurface(hs);
    HOST_CHECK_MSG(pl && pl->lpGbl->wWidth == 64, "a driver locks a surface by handle");
    NtGdiDdDeleteDirectDrawObject(h);
    HOST_CHECK_MSG(pl->lpGbl->wWidth == 64 && !EngLockDirectDrawSurface(hs) && EngUnlockDirectDrawSurface(pl),
                   "a deleted surface waits for the driver");
    HOST_CHECK_MSG(!EngUnlockDirectDrawSurface(NULL), "a NULL surface is refused");
    Finish("driver locks leave nothing behind");
}

int main(void)
{
    TestWddm();
    TestObjects();
    TestQuery();
    TestPlacement();
    TestDrawing();
    TestFlip();
    TestLoss();
    TestNoAgp();
    TestAgpPlacement();
    TestAgpLoss();
    TestKernelLock();
    return HOST_CHECK_DONE();
}
