/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ddraw.dll draws on video memory through the win32k DirectDraw services of an XDDM display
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
const GUID GUID_UpdateNonLocalHeap = { 0x42e02f17, 0x7b41, 0x11d2, { 0x8b, 0xff, 0x00, 0xa0, 0xc9, 0x83, 0xea, 0xf6 } };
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

#define PITCH 4096
#define VISIBLE (600 * PITCH)
#define HEAP_LINES 1000
#define OFFSCREEN (DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY)

enum { PlaceRuntime, PlaceDriver, PlaceUser, PlaceBlock, PlaceFail };

static struct
{
    LONG cEnable, cDisable, cCreate, cDestroy, cBlt, cFlip, cLock, cUnlock, cMap, cUnmap, cExclusive, cFree, cToGdi;
    LONG Placement, cStillDrawing, cFreeable, bLockHandled, bRefuseEnable, bMapFails;
    DWORD dwBltFlags;
    DDCOLORKEY ckSrc;
    PDD_SURFACE_LOCAL pFlipTarget;
    FLATPTR fpHeld;
} Drv;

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

static LONG cSecured;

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

static BYTE VideoMemory[(600 + HEAP_LINES) * PITCH] __attribute__((aligned(4096)));
static DWORD dwTestCaps, dwTestFxCaps, dwTestBits, dwTestSurfaceCaps, cBusy, bRefuseBlt;
static DDPIXELFORMAT TestFormat(DWORD dwBits)
{
    DDPIXELFORMAT f = { sizeof(f), DDPF_RGB, 0, {dwBits} };
    switch (dwBits)
    {
        case 8: f.dwFlags |= DDPF_PALETTEINDEXED8; break;
        case 15: f.dwRGBBitCount = 16; f.dwRBitMask = 0x7c00; f.dwGBitMask = 0x3e0; f.dwBBitMask = 0x1f; break;
        case 16: f.dwRBitMask = 0xf800; f.dwGBitMask = 0x7e0; f.dwBBitMask = 0x1f; break;
        default: f.dwRBitMask = 0xff0000; f.dwGBitMask = 0xff00; f.dwBBitMask = 0xff; break;
    }
    return f;
}
static DWORD GetPixelAt(const BYTE *p)
{
    DWORD dw = 0;
    memcpy(&dw, p, (dwTestBits + 1) / 8);
    return dw;
}
static BYTE *pjPixel(PDD_SURFACE_LOCAL p, LONG x, LONG y)
{
    HOST_CHECK(x >= 0 && y >= 0 && x < p->lpGbl->wWidth && y < p->lpGbl->wHeight);
    return VideoMemory + p->lpGbl->fpVidMem + y * p->lpGbl->lPitch + x * ((dwTestBits + 1) / 8);
}
static DWORD APIENTRY HalBlt(PDD_BLTDATA p)
{
    LONG x, y, w = p->rDest.right - p->rDest.left, h = p->rDest.bottom - p->rDest.top;
    DWORD dw;

    DRIVER_DD(p);
    Drv.dwBltFlags = p->dwFlags; Drv.ckSrc = p->bltFX.ddckSrcColorkey;
    if (bRefuseBlt) return DDHAL_DRIVER_NOTHANDLED;
    p->ddRVal = DD_OK;
    if (cBusy) { cBusy--; p->ddRVal = DDERR_WASSTILLDRAWING; return DDHAL_DRIVER_HANDLED; }
    Drv.cBlt++;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++)
        {
            if (p->dwFlags & DDBLT_DEPTHFILL)
            {
                PDD_SURFACE_GLOBAL g = p->lpDDDestSurface->lpGbl;
                HOST_CHECK((p->lpDDDestSurface->ddsCaps.dwCaps & DDSCAPS_ZBUFFER) && !(p->dwFlags & DDBLT_COLORFILL));
                memcpy(VideoMemory + g->fpVidMem + (p->rDest.top + y) * g->lPitch + (p->rDest.left + x) * 2, &p->bltFX.dwFillDepth, 2);
                continue;
            }
            if (p->dwFlags & DDBLT_COLORFILL) { memcpy(pjPixel(p->lpDDDestSurface, p->rDest.left + x, p->rDest.top + y), &p->bltFX.dwFillColor, (dwTestBits + 1) / 8); continue; }
            HOST_CHECK((p->dwFlags & DDBLT_ROP) && p->bltFX.dwROP == SRCCOPY);
            dw = GetPixelAt(pjPixel(p->lpDDSrcSurface, p->rSrc.left + x * (p->rSrc.right - p->rSrc.left) / w,
                                    p->rSrc.top + y * (p->rSrc.bottom - p->rSrc.top) / h));
            if (!(p->dwFlags & DDBLT_KEYSRCOVERRIDE) || dw != p->bltFX.ddckSrcColorkey.dwColorSpaceLowValue)
                memcpy(pjPixel(p->lpDDDestSurface, p->rDest.left + x, p->rDest.top + y), &dw, (dwTestBits + 1) / 8);
        }
    return DDHAL_DRIVER_HANDLED;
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
        p->fpProcess = (FLATPTR)VideoMemory;
    }
    else
    {
        HOST_CHECK(p->fpProcess == (FLATPTR)VideoMemory);
        Drv.cUnmap++;
    }
    p->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalCanCreate(PDD_CANCREATESURFACEDATA p)
{
    DRIVER_DD(p);
    p->ddRVal = p->bIsDifferentPixelFormat && !(p->lpDDSurfaceDesc->ddpfPixelFormat.dwFlags & DDPF_ZBUFFER) ? DDERR_INVALIDPIXELFORMAT : DD_OK;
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
        case PlaceDriver:
            g->fpVidMem = 0x700000;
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
    ph->ddCaps.dwCaps = dwTestCaps;
    ph->ddCaps.dwCKeyCaps = DDCKEYCAPS_SRCBLT;
    ph->ddCaps.dwFXCaps = dwTestFxCaps;
    ph->ddCaps.ddsCaps.dwCaps = dwTestSurfaceCaps;
    ph->lpD3DGlobalDriverData = (PVOID)0xdeadbeef;
    ph->vmiData.dwDisplayWidth = 800;
    ph->vmiData.dwDisplayHeight = 600;
    ph->vmiData.lDisplayPitch = PITCH;
    ph->vmiData.pvPrimary = (PVOID)0xdeadbeef;
    ph->vmiData.dwOffscreenAlign = 16;
    ph->vmiData.ddpfDisplay = TestFormat(dwTestBits);
    *pcHeaps = 1;
    *pc4 = 1;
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

static VOID Start(VOID)
{
    RtlZeroMemory(&Pdev, sizeof(Pdev));
    RtlZeroMemory(&Drv, sizeof(Drv));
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


#define _WINBASE_
#define _WINTERNL_
#define InterlockedIncrement(p) __sync_add_and_fetch(p, 1)
#define InterlockedDecrement(p) __sync_sub_and_fetch(p, 1)
#define GetCurrentProcess() ((HANDLE)(LONG_PTR)-1)

static LONG cSleeps, cMemoryDcs, cDeviceDcs, cGdiFlush, bMemoryDcFails;
static D3DKMT_CREATEDCFROMMEMORY LastDc;
static BOOL bWow64;

static BOOL IsWow64Process(HANDLE hProcess, PBOOL Wow64Process)
{
    *Wow64Process = bWow64;
    return TRUE;
}

static VOID Sleep(DWORD dwMilliseconds)
{
    cSleeps++;
}

#include "dll/directx/wine/ddraw/hal.c"

BOOL WINAPI GdiFlush(VOID)
{
    cGdiFlush++;
    return TRUE;
}

HDC WINAPI CreateCompatibleDC(HDC hdc)
{
    cDeviceDcs++;
    return (HDC)0x10;
}

BOOL WINAPI DeleteDC(HDC hdc)
{
    HOST_CHECK(hdc == (HDC)0x10);
    cDeviceDcs--;
    return TRUE;
}

NTSTATUS APIENTRY D3DKMTCreateDCFromMemory(D3DKMT_CREATEDCFROMMEMORY *p)
{
    if (bMemoryDcFails)
        return STATUS_UNSUCCESSFUL;
    cMemoryDcs++;
    p->hDc = (HDC)0x20;
    p->hBitmap = (HANDLE)0x30;
    LastDc = *p;
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY D3DKMTDestroyDCFromMemory(const D3DKMT_DESTROYDCFROMMEMORY *p)
{
    HOST_CHECK(p->hDc == (HDC)0x20 && p->hBitmap == (HANDLE)0x30);
    cMemoryDcs--;
    return STATUS_SUCCESS;
}

#include "wined3d_flags.inc"

#define Expect(Name, Ok) HOST_CHECK_MSG(Ok, "%s", Name)

static const DDPIXELFORMAT Rgb32 = { sizeof(DDPIXELFORMAT), DDPF_RGB, 0, {32}, {0xff0000}, {0xff00}, {0xff}, {0} };
#define FULL_FX (DDFXCAPS_BLTSTRETCHX | DDFXCAPS_BLTSTRETCHY | DDFXCAPS_BLTSHRINKX | DDFXCAPS_BLTSHRINKY)
static RECT R(LONG l, LONG t, LONG r, LONG b) { RECT rc = { l, t, r, b }; return rc; }
static struct ddraw_hal *OpenDepth(DWORD dwBits, DWORD dwCaps, DWORD dwFx)
{
    memset(VideoMemory, 0, sizeof(VideoMemory));
    cSleeps = cBusy = bRefuseBlt = cGdiFlush = bMemoryDcFails = 0;
    dwTestCaps = dwCaps | DDCAPS_3D | DDCAPS_OVERLAY; dwTestFxCaps = dwFx; dwTestBits = dwBits;
    Start();
    return ddraw_hal_create((HDC)&Screen, NULL);
}
struct xddm_storage { LONG cRefs; unsigned int cSurfaces; struct ddraw_hal_surface *Surfaces[8]; };
static struct ddraw_hal *pOwner;
static LONG cOwnerRefs, cChains, cChainFlips, cShowDesktop, cChainRestores;
static DWORD dwOwnerMode;
static struct { struct wined3d_texture *pTexture; struct xddm_storage *pChain; unsigned int i; } LastAttach[2];
static struct { struct wined3d_texture *pTexture; BOOL bWrite; } Syncs[8];
static LONG cSyncs, cAttaches;

struct xddm_device *__cdecl wined3d_xddm_device_acquire(struct wined3d_device *device)
{
    if (device != (struct wined3d_device *)0x99) return NULL;
    cOwnerRefs++;
    return (struct xddm_device *)pOwner;
}
void __cdecl wined3d_xddm_device_release(struct xddm_device *kernel) { HOST_CHECK(kernel == (PVOID)pOwner); cOwnerRefs--; }
HANDLE __cdecl wined3d_xddm_device_object(const struct xddm_device *kernel) { return ((struct ddraw_hal *)kernel)->object; }
BOOL __cdecl wined3d_xddm_device_refresh(struct xddm_device *kernel, DWORD *mode)
{
    BOOL bNew = FALSE, bOk = NtGdiDdReenableDirectDrawObject(pOwner->object, &bNew);
    if (bNew) { dwOwnerMode++; pOwner->visible = pOwner->gdi; hal_query(pOwner); }
    *mode = dwOwnerMode;
    return bOk;
}
void __cdecl wined3d_xddm_device_show_desktop(struct xddm_device *kernel) { cShowDesktop++; ddraw_hal_show_gdi(pOwner); }
HRESULT __cdecl wined3d_xddm_chain_create(struct wined3d_device *device, const DDPIXELFORMAT *format, DWORD caps,
        DWORD width, DWORD height, unsigned int count, struct xddm_storage **chain)
{
    HRESULT hr;
    HOST_CHECK(device == (struct wined3d_device *)0x99);
    *chain = calloc(1, sizeof(**chain));
    hr = ddraw_hal_create_surfaces(pOwner, format, caps, width, height, count, (*chain)->Surfaces);
    if (hr != DD_OK) { free(*chain); *chain = NULL; return hr; }
    (*chain)->cRefs = 1; (*chain)->cSurfaces = count; cChains++;
    return DD_OK;
}
void __cdecl wined3d_xddm_chain_incref(struct xddm_storage *chain) { chain->cRefs++; }
void __cdecl wined3d_xddm_chain_decref(struct xddm_storage *chain)
{
    unsigned int i;
    HOST_CHECK(chain->cRefs > 0);
    if (--chain->cRefs) return;
    for (i = chain->cSurfaces; i--;) ddraw_hal_surface_destroy(chain->Surfaces[i]);
    free(chain); cChains--;
}
HRESULT __cdecl wined3d_xddm_chain_restore(struct xddm_storage *chain) { cChainRestores++; return ddraw_hal_restore_surfaces(chain->Surfaces, chain->cSurfaces); }
HANDLE __cdecl wined3d_xddm_chain_surface(const struct xddm_storage *chain, unsigned int index, LONG *pitch)
{
    HOST_CHECK(index < chain->cSurfaces);
    *pitch = chain->Surfaces[index]->pitch;
    return chain->Surfaces[index]->handle;
}
HRESULT __cdecl wined3d_xddm_chain_flip(struct xddm_storage *chain, unsigned int index, DWORD flags)
{
    unsigned int i;
    cChainFlips++;
    for (i = 0; chain->Surfaces[i]->handle != pOwner->visible; i++) ;
    return ddraw_hal_surface_flip(chain->Surfaces[i], chain->Surfaces[index], flags, !(flags & DDFLIP_DONOTWAIT));
}
void __cdecl wined3d_xddm_texture_attach(struct wined3d_texture *texture, struct xddm_storage *chain, unsigned int index)
{
    LastAttach[cAttaches % 2].pTexture = texture; LastAttach[cAttaches % 2].pChain = chain; LastAttach[cAttaches++ % 2].i = index;
}
void __cdecl wined3d_xddm_texture_sync(struct wined3d_texture *texture, BOOL write)
{
    Syncs[cSyncs % 8].pTexture = texture; Syncs[cSyncs++ % 8].bWrite = write;
}
static BOOL Synced(LONG c, struct wined3d_texture *a, BOOL aw, struct wined3d_texture *b, BOOL bw)
{
    BOOL bOk = cSyncs == c && (c < 1 || (Syncs[0].pTexture == a && Syncs[0].bWrite == aw)) && (c < 2 || (Syncs[1].pTexture == b && Syncs[1].bWrite == bw));
    cSyncs = 0;
    return bOk;
}
static struct ddraw_hal *OpenShared(DWORD dwCaps, DWORD dwFx)
{
    pOwner = OpenDepth(32, dwCaps, dwFx);
    dwOwnerMode = 5;
    cChainFlips = cShowDesktop = cChainRestores = cSyncs = cAttaches = 0;
    return ddraw_hal_create((HDC)&Screen, (struct wined3d_device *)0x99);
}
static void CloseShared(struct ddraw_hal *hal)
{
    ddraw_hal_decref(hal);
    HOST_CHECK(!cOwnerRefs && !cChains && pOwner->refcount == 1);
    ddraw_hal_decref(pOwner);
}
static struct ddraw_hal *Open(DWORD dwCaps, DWORD dwFx) { return OpenDepth(32, dwCaps, dwFx); }
static void ChangeMode(DWORD dwBits)
{
    Lose();
    DDRAW_vDetachDevice(&Pdev);
    dwTestBits = dwBits;
    DDRAW_vAttachDevice(&Pdev);
}
static DWORD Pixel(struct ddraw_hal_surface *s, LONG x, LONG y)
{
    RECT rc = R(x, y, x + 1, y + 1);
    void *pv;
    DWORD dw = 0xdead;
    if (ddraw_hal_surface_lock(s, &rc, DDLOCK_READONLY, &pv) == DD_OK) { dw = GetPixelAt(pv); ddraw_hal_surface_unlock(s); }
    return dw;
}
static struct ddraw_hal_surface *Off(struct ddraw_hal *hal, DWORD cx, DWORD cy)
{
    struct ddraw_hal_surface *s = NULL;
    ddraw_hal_create_surfaces(hal, &hal->format, DDSCAPS_OFFSCREENPLAIN, cx, cy, 1, &s);
    return s;
}

static void TestNoHal(void)
{
    struct ddraw_hal *hal;

    Start();
    DDRAW_vDetachDevice(&Pdev);
    Pdev.pfn.GetDirectDrawInfo = NULL;
    DDRAW_vAttachDevice(&Pdev);
    Expect("a WDDM display gives ddraw no HAL", ddraw_hal_create((HDC)&Screen, NULL) == NULL);
    Finish("a WDDM display keeps its route");

    bWow64 = TRUE;
    hal = Open(DDCAPS_BLT, 0);
    Expect("a 32-bit process on a 64-bit system gets a HAL", hal && hal->usable && hal->width == 800);
    if (hal)
        ddraw_hal_decref(hal);
    bWow64 = FALSE;
    Finish("a 32-bit process releases its HAL");

    hal = Open(DDCAPS_BLT, 0);
    Expect("an XDDM display gives ddraw a HAL", hal && hal->usable && hal->width == 800 && hal->height == 600);
    Expect("3D and overlays are not offered", hal->caps == DDCAPS_BLT);
    Expect("the display format is supported", ddraw_hal_supports(hal, &Rgb32, DDSCAPS_OFFSCREENPLAIN, 0, 64, 16));
    Expect("system memory, textures and depth buffers keep their route",
           !ddraw_hal_supports(hal, &Rgb32, DDSCAPS_SYSTEMMEMORY, 0, 64, 16) && !ddraw_hal_supports(hal, &Rgb32, DDSCAPS_TEXTURE, 0, 64, 16) &&
           !ddraw_hal_supports(hal, &Rgb32, DDSCAPS_ZBUFFER, 0, 64, 16) && !ddraw_hal_supports(hal, &Rgb32, DDSCAPS_3DDEVICE, 0, 64, 16));
    {
        DDPIXELFORMAT f = Rgb32;
        f.dwRGBBitCount = 16;
        Expect("another format keeps its route", !ddraw_hal_supports(hal, &f, DDSCAPS_OFFSCREENPLAIN, 0, 64, 16));
    }
    Expect("a primary covers the display", ddraw_hal_supports(hal, &Rgb32, DDSCAPS_PRIMARYSURFACE, 0, 800, 600) &&
           !ddraw_hal_supports(hal, &Rgb32, DDSCAPS_PRIMARYSURFACE, 0, 640, 480));
    ddraw_hal_decref(hal);
    Finish("a HAL leaves nothing behind");
}

static void TestDraw(void)
{
    struct ddraw_hal *hal = Open(DDCAPS_BLT | DDCAPS_BLTCOLORFILL | DDCAPS_COLORKEY | DDCAPS_BLTSTRETCH, FULL_FX);
    struct ddraw_hal_surface *a = Off(hal, 64, 16), *b = Off(hal, 64, 16);
    RECT all = R(0, 0, 64, 16), part = R(8, 4, 16, 8), big = R(0, 0, 16, 8);
    DWORD key = 0x00ff00;
    void *pv;

    Expect("surfaces live in video memory", a && b && a->pitch > 0 && (a->caps & DDSCAPS_VIDEOMEMORY));
    Expect("the driver fills", ddraw_hal_surface_fill(a, &part, 0x123456, TRUE) == DD_OK && Drv.cBlt == 1 && !Drv.cLock &&
           Pixel(a, 8, 4) == 0x123456 && Pixel(a, 7, 4) == 0 && Pixel(a, 16, 7) == 0 && Pixel(a, 15, 7) == 0x123456);
    Expect("the driver copies", ddraw_hal_surface_copy(b, &all, a, &all, NULL, TRUE) == DD_OK && Drv.cBlt == 2 && Pixel(b, 9, 5) == 0x123456);
    ddraw_hal_surface_fill(a, &all, key, TRUE);
    ddraw_hal_surface_fill(a, &part, 0x42, TRUE);
    Expect("the driver keeps keyed pixels", ddraw_hal_surface_copy(b, &all, a, &all, &key, TRUE) == DD_OK &&
           (Drv.dwBltFlags & DDBLT_KEYSRCOVERRIDE) && Pixel(b, 0, 0) == 0 && Pixel(b, 8, 4) == 0x42);
    Expect("the driver stretches", ddraw_hal_surface_copy(b, &big, a, &part, NULL, TRUE) == DD_OK && Pixel(b, 15, 7) == 0x42);
    Expect("an overlapping stretch is not sent to the driver", ddraw_hal_surface_copy(a, &big, a, &part, NULL, TRUE) == DDERR_UNSUPPORTED);
    cBusy = 3;
    Expect("a busy driver is waited for", ddraw_hal_surface_fill(a, &all, 1, TRUE) == DD_OK && cSleeps == 3);
    cBusy = 1;
    Expect("a caller can refuse to wait", ddraw_hal_surface_fill(a, &all, 2, FALSE) == DDERR_WASSTILLDRAWING && Pixel(a, 0, 0) == 1);
    bRefuseBlt = 1;
    Expect("a refused copy is reported", ddraw_hal_surface_copy(b, &all, a, &all, NULL, TRUE) == DDERR_UNSUPPORTED);
    Expect("a refused fill is drawn by the processor", ddraw_hal_surface_fill(a, &part, 0x77, TRUE) == DD_OK &&
           Pixel(a, 8, 4) == 0x77 && Pixel(a, 15, 7) == 0x77 && Pixel(a, 16, 7) == 1 && Pixel(a, 8, 8) == 1);
    bRefuseBlt = 0;
    Expect("a locked surface is busy", ddraw_hal_surface_lock(a, NULL, 0, &pv) == DD_OK && pv &&
           ddraw_hal_surface_lock(a, NULL, 0, &pv) == DDERR_SURFACEBUSY && !pv && ddraw_hal_surface_fill(a, &all, 1, TRUE) == DDERR_SURFACEBUSY &&
           ddraw_hal_surface_copy(b, &all, a, &all, NULL, TRUE) == DDERR_SURFACEBUSY);
    Expect("one lock takes one unlock", ddraw_hal_surface_unlock(a) == DD_OK && ddraw_hal_surface_unlock(a) == DDERR_NOTLOCKED);
    part.right = 65;
    Expect("a rectangle outside the surface is refused", ddraw_hal_surface_fill(a, &part, 1, TRUE) == DDERR_INVALIDRECT);
    ddraw_hal_surface_destroy(a);
    ddraw_hal_decref(hal);
    ddraw_hal_surface_destroy(b);
    Finish("a surface outlives the DirectDraw object");

    hal = Open(DDCAPS_BLT, 0);
    a = Off(hal, 64, 16); b = Off(hal, 64, 16);
    part = R(8, 4, 16, 8);
    Expect("operations the driver does not offer never reach it", ddraw_hal_surface_copy(b, &all, a, &all, &key, TRUE) == DDERR_UNSUPPORTED &&
           ddraw_hal_surface_copy(b, &all, a, &part, NULL, TRUE) == DDERR_UNSUPPORTED && ddraw_hal_surface_fill(a, &all, 5, TRUE) == DD_OK &&
           !Drv.cBlt && Pixel(a, 63, 15) == 5);
    ddraw_hal_surface_destroy(a); ddraw_hal_surface_destroy(b); ddraw_hal_decref(hal);
    Finish("a simple driver leaves nothing behind");
}

static void TestDepth(DWORD dwBits, D3DDDIFORMAT DcFormat)
{
    static char sz[160];
#define DEPTH(what) (snprintf(sz, sizeof(sz), "%u bpp: %s", (unsigned)dwBits, what), sz)
    struct ddraw_hal *hal = OpenDepth(dwBits, DDCAPS_BLT | DDCAPS_BLTCOLORFILL | DDCAPS_COLORKEY, 0);
    DWORD cj = (dwBits + 1) / 8, dwMax = cj == 4 ? ~0u : (1u << cj * 8) - 1, x;
    DWORD a1 = 0x1234a5a7 & dwMax, a2 = 0x0055c35b & dwMax, key = 0x00fe81e3 & (dwBits == 15 ? 0x7fff : dwMax), used = dwBits == 15 ? 0x7fff : dwBits == 32 ? 0xffffff : dwMax;
    DDPIXELFORMAT f = TestFormat(dwBits), g = f;
    struct ddraw_hal_surface *a = Off(hal, 64, 16), *b = Off(hal, 64, 16), *c[2];
    RECT all = R(0, 0, 64, 16), part = R(5, 4, 12, 6);
    BYTE System[2][7 * 4], Read[2][7 * 4];
    HDC dc;

    Expect(DEPTH("the display format is supported"), ddraw_hal_supports(hal, &f, DDSCAPS_OFFSCREENPLAIN, 0, 64, 16) &&
           ddraw_hal_supports(hal, &f, DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX, 0, 800, 600));
    g.dwRGBBitCount = dwBits == 32 ? 24 : 32; g.dwFlags = DDPF_RGB;
    Expect(DEPTH("another depth keeps its route"), !ddraw_hal_supports(hal, &g, DDSCAPS_OFFSCREENPLAIN, 0, 64, 16));
    Expect(DEPTH("the driver fills"), ddraw_hal_surface_fill(a, &part, a1, TRUE) == DD_OK && Drv.cBlt == 1 && Pixel(a, 5, 4) == a1 && Pixel(a, 11, 5) == a1 &&
           Pixel(a, 4, 4) == 0 && Pixel(a, 12, 5) == 0);
    ddraw_hal_surface_fill(b, &all, a2, TRUE);
    x = 0;
    Expect(DEPTH("the driver copies with a key"), ddraw_hal_surface_copy(b, &all, a, &all, &x, TRUE) == DD_OK && Drv.cBlt == 3 && Pixel(b, 5, 4) == a1 && Pixel(b, 4, 4) == a2);
    bRefuseBlt = 1;
    Expect(DEPTH("the processor fills"), ddraw_hal_surface_fill(a, &part, a2, TRUE) == DD_OK && Pixel(a, 5, 4) == a2 && Pixel(a, 11, 5) == a2 &&
           Pixel(a, 4, 4) == 0 && Pixel(a, 12, 4) == 0 && Pixel(a, 5, 6) == 0);
    bRefuseBlt = 0;
    for (x = 0; x < 14; x++) memcpy(&System[x / 7][x % 7 * cj], x % 3 == 1 ? &key : &a1, cj);
    Expect(DEPTH("an upload skips its key"), ddraw_hal_surface_write(a, &part, System, sizeof(System[0]), &key, FALSE) == DD_OK &&
           Pixel(a, 5, 4) == a1 && Pixel(a, 6, 4) == a2 && Pixel(a, 7, 4) == a1 && Pixel(a, 11, 5) == a2 && Pixel(a, 12, 5) == 0);
    x = key | (dwMax & ~used);
    memcpy(&System[0][0], &x, cj);
    ddraw_hal_surface_fill(a, &part, a2, TRUE);
    ddraw_hal_surface_write(a, &part, System, sizeof(System[0]), &key, FALSE);
    Expect(DEPTH("a key ignores unused bits"), Pixel(a, 5, 4) == a2);
    ddraw_hal_surface_write(a, &part, System, sizeof(System[0]), NULL, FALSE);
    memset(Read, 0xee, sizeof(Read));
    Expect(DEPTH("a download is exact"), ddraw_hal_surface_read(a, &part, Read, sizeof(Read[0])) == DD_OK && !memcmp(Read[0], System[0], 7 * cj) &&
           !memcmp(Read[1], System[1], 7 * cj) && (cj == 4 || Read[0][7 * cj] == 0xee));
    Expect(DEPTH("a DC has the depth of the display"), ddraw_hal_surface_get_dc(a, &dc) == DD_OK && LastDc.Format == DcFormat && LastDc.Pitch == a->pitch &&
           ddraw_hal_surface_release_dc(a) == DD_OK);
    ddraw_hal_surface_destroy(a); ddraw_hal_surface_destroy(b);
    Expect(DEPTH("a chain flips"), ddraw_hal_create_surfaces(hal, &hal->format, DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX, 800, 600, 2, c) == DD_OK &&
           ddraw_hal_surface_flip(c[0], c[1], 0, TRUE) == DD_OK && hal->visible == c[1]->handle);
    Lose();
    Expect(DEPTH("a chain is restored"), ddraw_hal_restore_surfaces(c, 2) == DD_OK);
    ddraw_hal_surface_destroy(c[1]); ddraw_hal_surface_destroy(c[0]); ddraw_hal_decref(hal);
    Finish(DEPTH("nothing is left behind"));
}

static void TestIndexedFlags(void)
{
    struct ddraw_hal *hal = OpenDepth(8, DDCAPS_BLT, 0);
    DDPIXELFORMAT f = TestFormat(8);

    hal->format.dwRBitMask = 0xe0; hal->format.dwGBitMask = 0x1c; hal->format.dwBBitMask = 3;
    Expect("masks mean nothing in a palette-indexed format", ddraw_hal_supports(hal, &f, DDSCAPS_OFFSCREENPLAIN, 0, 64, 16));
    f.dwFlags = DDPF_PALETTEINDEXED8;
    Expect("a palette-indexed format needs no RGB flag", ddraw_hal_supports(hal, &f, DDSCAPS_OFFSCREENPLAIN, 0, 64, 16));
    f.dwFlags = DDPF_RGB;
    Expect("8 bit RGB is not palette-indexed", !ddraw_hal_supports(hal, &f, DDSCAPS_OFFSCREENPLAIN, 0, 64, 16));
    ddraw_hal_decref(hal);
    Finish("palette-indexed formats leave nothing behind");
}

static void TestTransfer(void)
{
    struct ddraw_hal *hal = Open(DDCAPS_BLT | DDCAPS_BLTCOLORFILL, 0);
    struct ddraw_hal_surface *a = Off(hal, 64, 16), *b = Off(hal, 64, 16), *p;
    RECT all = R(0, 0, 64, 16), part = R(8, 4, 12, 6), other = R(20, 4, 24, 6);
    DWORD System[8] = { 0xff000001, 9, 3, 9, 5, 6, 7, 8 }, Read[64 * 16], key = 9;
    void *pv;

    ddraw_hal_surface_fill(a, &all, 0xaa, TRUE);
    Expect("keyed pixels are skipped on upload", ddraw_hal_surface_write(a, &part, System, 16, &key, FALSE) == DD_OK &&
           Pixel(a, 8, 4) == 0xff000001 && Pixel(a, 9, 4) == 0xaa && Pixel(a, 10, 4) == 3 && Pixel(a, 11, 4) == 0xaa && Pixel(a, 11, 5) == 8);
    ddraw_hal_surface_write(a, &part, System, 16, NULL, FALSE);
    Expect("an opaque upload covers the rectangle only", Pixel(a, 9, 4) == 9 && Pixel(a, 12, 4) == 0xaa && Pixel(a, 8, 6) == 0xaa);
    Expect("a fresh surface has no system copy", !ddraw_hal_surface_is_cached(a, &part));
    Expect("a download is exact", ddraw_hal_surface_read(a, &all, Read, 256) == DD_OK && Read[4 * 64 + 9] == 9 && Read[63] == 0xaa);
    Expect("a download is remembered", ddraw_hal_surface_is_cached(a, &all) && ddraw_hal_surface_is_cached(a, &part));
    ddraw_hal_surface_lock(a, NULL, DDLOCK_READONLY, &pv); ddraw_hal_surface_unlock(a);
    Expect("a read-only lock keeps the copy", ddraw_hal_surface_is_cached(a, &all));
    ddraw_hal_surface_lock(a, &part, 0, &pv); ddraw_hal_surface_unlock(a);
    Expect("a write lock drops the copy", !ddraw_hal_surface_is_cached(a, &part));
    ddraw_hal_surface_read(a, &part, Read, 256);
    Expect("only the downloaded part is remembered", ddraw_hal_surface_is_cached(a, &part) && !ddraw_hal_surface_is_cached(a, &all));
    ddraw_hal_surface_fill(a, &other, 1, TRUE);
    Expect("a fill elsewhere keeps the copy", ddraw_hal_surface_is_cached(a, &part));
    ddraw_hal_surface_fill(a, &part, 1, TRUE);
    Expect("a fill over it drops the copy", !ddraw_hal_surface_is_cached(a, &part));
    ddraw_hal_surface_read(a, &part, Read, 256);
    ddraw_hal_surface_copy(a, &part, b, &part, NULL, TRUE);
    Expect("a copy over it drops the copy", !ddraw_hal_surface_is_cached(a, &part));
    ddraw_hal_surface_write(a, &part, System, 16, NULL, TRUE);
    Expect("writing the system copy back keeps it", ddraw_hal_surface_is_cached(a, &part));
    ddraw_hal_surface_write(a, &part, System, 16, NULL, FALSE);
    Expect("an upload from elsewhere drops the copy", !ddraw_hal_surface_is_cached(a, &part));

    ddraw_hal_create_surfaces(hal, &hal->format, DDSCAPS_PRIMARYSURFACE, 800, 600, 1, &p);
    ddraw_hal_surface_read(p, &part, Read, 256);
    Expect("the desktop is never remembered", !ddraw_hal_surface_is_cached(p, &part));
    ddraw_hal_surface_write(p, &part, System, 16, NULL, TRUE);
    Expect("not even after an upload", !ddraw_hal_surface_is_cached(p, &part) && Pixel(p, 8, 4) == 0xff000001);
    ddraw_hal_surface_destroy(p); ddraw_hal_surface_destroy(a); ddraw_hal_surface_destroy(b); ddraw_hal_decref(hal);
    Finish("transfers leave nothing behind");
}

static void TestFlipping(void)
{
    struct ddraw_hal *hal = Open(DDCAPS_BLT, 0);
    struct ddraw_hal_surface *c[3], *x = NULL;
    HANDLE hOld;

    Expect("a chain is created at once", ddraw_hal_create_surfaces(hal, &hal->format, DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX | DDSCAPS_FRONTBUFFER,
           800, 600, 2, c) == DD_OK && hal->gdi == c[0]->handle && hal->visible == c[0]->handle);
    Expect("only the front is the primary", (c[0]->caps & DDSCAPS_PRIMARYSURFACE) && !(c[1]->caps & (DDSCAPS_PRIMARYSURFACE | DDSCAPS_FRONTBUFFER)) &&
           (c[1]->caps & DDSCAPS_BACKBUFFER));
    Expect("the driver sees the chain", ((PDDSURFOBJ)gpDdHandles[(ULONG_PTR)c[0]->handle & DDHANDLE_INDEX_MASK].pObject)->ddLocal.lpAttachList != NULL);
    Expect("the chain ends at the last buffer", ((PDDSURFOBJ)gpDdHandles[(ULONG_PTR)c[1]->handle & DDHANDLE_INDEX_MASK].pObject)->ddLocal.lpAttachList == NULL);
    Expect("there is one primary", ddraw_hal_create_surfaces(hal, &hal->format, DDSCAPS_PRIMARYSURFACE, 800, 600, 1, &x) == DDERR_PRIMARYSURFACEALREADYEXISTS && !x);
    ddraw_hal_set_exclusive(hal, TRUE); ddraw_hal_set_exclusive(hal, TRUE);
    Expect("exclusive mode is entered once", Drv.cExclusive == 1);
    Drv.cStillDrawing = 2;
    Expect("a flip waits and shows the back buffer", ddraw_hal_surface_flip(c[0], c[1], DDFLIP_WAIT, TRUE) == DD_OK && cSleeps == 2 &&
           hal->visible == c[1]->handle && Pdev.pDirectDraw->pVisible && Drv.cToGdi == 1);
    Drv.cStillDrawing = 1;
    Expect("a flip can refuse to wait", ddraw_hal_surface_flip(c[1], c[0], 0, FALSE) == DDERR_WASSTILLDRAWING && hal->visible == c[1]->handle);
    ddraw_hal_show_gdi(hal);
    Expect("deactivation shows the desktop", hal->visible == c[0]->handle && !Pdev.pDirectDraw->pVisible);
    ddraw_hal_show_gdi(hal);
    Expect("the desktop is shown once", Drv.cFlip == 2);

    ddraw_hal_surface_flip(c[0], c[1], 0, TRUE);
    hOld = c[1]->handle;
    Lose();
    Expect("a mode change loses the chain", ddraw_hal_surface_lost(c[0]) && ddraw_hal_surface_lost(c[1]) &&
           ddraw_hal_surface_flip(c[0], c[1], 0, TRUE) == DDERR_SURFACELOST);
    Expect("the chain is restored with its handles", ddraw_hal_refresh(hal) && hal->visible == c[0]->handle &&
           ddraw_hal_restore_surfaces(c, 2) == DD_OK && c[1]->handle == hOld && !ddraw_hal_surface_lost(c[0]) && !ddraw_hal_surface_lost(c[1]));
    Expect("exclusive mode is entered again", Drv.cExclusive == 1);
    Expect("the restored chain flips", ddraw_hal_surface_flip(c[0], c[1], 0, TRUE) == DD_OK);
    ChangeMode(16);
    Expect("another mode is the wrong mode", ddraw_hal_restore_surfaces(c, 2) == DDERR_WRONGMODE);
    ChangeMode(32);
    Expect("the old mode restores it", ddraw_hal_restore_surfaces(c, 2) == DD_OK);
    ddraw_hal_surface_flip(c[0], c[1], 0, TRUE);
    ddraw_hal_surface_destroy(c[1]);
    Expect("destroying the visible surface shows the desktop", hal->visible == c[0]->handle && !Pdev.pDirectDraw->pVisible);
    ddraw_hal_surface_destroy(c[0]);
    Expect("the next primary can be created", !hal->gdi && ddraw_hal_create_surfaces(hal, &hal->format, DDSCAPS_PRIMARYSURFACE, 800, 600, 1, &x) == DD_OK);
    ddraw_hal_surface_destroy(x);
    ddraw_hal_set_exclusive(hal, FALSE);
    ddraw_hal_decref(hal);
    Finish("flipping leaves nothing behind");

    hal = Open(DDCAPS_BLT, 0);
    Expect("a chain that does not fit is not created", ddraw_hal_create_surfaces(hal, &hal->format, DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP, 800, 600, 3, c) ==
           DDERR_OUTOFVIDEOMEMORY && !c[0] && !c[1] && !c[2] && !hal->gdi && hal->refcount == 1);
    ddraw_hal_decref(hal);
    Finish("a failed chain leaves nothing behind");
}

static void TestServices(void)
{
    struct ddraw_hal *hal = Open(DDCAPS_BLT, 0);
    struct ddraw_hal_surface *a = Off(hal, 64, 16);
    DWORD dwTotal = 0, dwFree = 0, dwLine;
    BOOL bVb = FALSE;
    HRESULT hr;
    HDC dc;

    Expect("free video memory is reported", ddraw_hal_available_memory(hal, 0, &dwTotal, &dwFree) && dwTotal && dwFree && dwFree < dwTotal);
    Expect("vertical blank is reported", ddraw_hal_wait_vertical_blank(hal, DDWAITVB_I_TESTVB, &bVb) && bVb);
    Expect("a driver without a scan line says so", !ddraw_hal_scan_line(hal, &dwLine, &hr));
    Expect("an idle surface can be drawn", ddraw_hal_surface_status(a, FALSE, DDGBS_CANBLT) == DD_OK && ddraw_hal_surface_status(a, TRUE, DDGFS_CANFLIP) == DD_OK);
    Expect("a DC draws on video memory", ddraw_hal_surface_get_dc(a, &dc) == DD_OK && dc && LastDc.Format == D3DDDIFMT_X8R8G8B8 &&
           LastDc.Width == 64 && LastDc.Height == 16 && LastDc.Pitch == a->pitch && (BYTE *)LastDc.pMemory > VideoMemory && a->locked);
    Expect("a surface has one DC", ddraw_hal_surface_get_dc(a, &dc) == DDERR_DCALREADYCREATED);
    Expect("releasing the DC flushes and unlocks", ddraw_hal_surface_release_dc(a) == DD_OK && cGdiFlush == 1 && !a->locked && !cMemoryDcs &&
           ddraw_hal_surface_release_dc(a) == DDERR_NODC);
    bMemoryDcFails = 1;
    Expect("a refused DC unlocks the surface", ddraw_hal_surface_get_dc(a, &dc) == DDERR_CANTCREATEDC && !dc && !a->locked);
    bMemoryDcFails = 0;
    ddraw_hal_surface_get_dc(a, &dc);
    ddraw_hal_surface_destroy(a);
    Expect("destroying a surface releases its DC", !cMemoryDcs && !cDeviceDcs);
    ddraw_hal_decref(hal);
    Finish("services leave nothing behind");
}

#define FIXME(...) ((void)0)
#define SUCCEEDED(hr) ((HRESULT)(hr) >= 0)
#define FAILED(hr) ((HRESULT)(hr) < 0)
#define DDRAW_SURFACE_READ 1
#define DDRAW_SURFACE_RW 3
typedef struct { void *lpVtbl; } IDirectDrawSurface;
enum wined3d_texture_filter_type { WINED3D_TEXF_POINT };
enum { DDRAW_DEVICE_STATE_OK, DDRAW_DEVICE_STATE_LOST };
struct wined3d_texture { DWORD *Bits; DWORD cx, cy; int cMapped; };
struct wined3d_device_context { int cBlt; };
struct wined3d_map_desc { UINT row_pitch, slice_pitch; void *data; };
struct wined3d_box { UINT left, top, right, bottom, front, back; };
struct wined3d_color_key { DWORD color_space_low_value, color_space_high_value; };
struct wined3d_blt_fx { DWORD fx; struct wined3d_color_key dst_color_key, src_color_key; };
struct ddraw { struct wined3d_device_context *immediate_context; LONG device_state; struct ddraw_surface *primary; struct wined3d_texture *gdi_surface; };
struct ddraw_palette { int Unused; };
struct ddraw_surface
{
    struct ddraw_palette *palette;
    IDirectDrawSurface IDirectDrawSurface_iface;
    struct ddraw *ddraw;
    struct wined3d_texture *wined3d_texture;
    unsigned int sub_resource_idx;
    struct ddraw_surface *complex_array[1];
    unsigned int is_lost;
    DDSURFACEDESC2 surface_desc;
    struct ddraw_hal_surface *hal;
};
#define impl_from_IDirectDrawSurface(p) CONTAINING_RECORD(p, struct ddraw_surface, IDirectDrawSurface_iface)
#define ddraw_surface_get_default_texture(s, f) ((s)->wined3d_texture)
#define ddraw_surface_get_any_texture(s, f) ((s)->wined3d_texture)
#define wined3d_texture_get_resource(t) (t)
BOOL WINAPI SetRect(LPRECT p, int l, int t, int r, int b) { *p = R(l, t, r, b); return TRUE; }
BOOL WINAPI SetRectEmpty(LPRECT p) { *p = R(0, 0, 0, 0); return TRUE; }
static void wined3d_box_set(struct wined3d_box *p, UINT l, UINT t, UINT r, UINT b, UINT f, UINT k) { *p = (struct wined3d_box){ l, t, r, b, f, k }; }
static HRESULT wined3d_resource_map(struct wined3d_texture *t, UINT i, struct wined3d_map_desc *d, const struct wined3d_box *b, DWORD f)
{
    HOST_CHECK(!t->cMapped && b->right <= t->cx && b->bottom <= t->cy);
    t->cMapped++; d->row_pitch = t->cx * 4; d->data = t->Bits + b->top * t->cx + b->left;
    return DD_OK;
}
static HRESULT wined3d_resource_unmap(struct wined3d_texture *t, UINT i) { HOST_CHECK(t->cMapped == 1); t->cMapped--; return DD_OK; }
static HRESULT wined3d_device_context_blt(struct wined3d_device_context *c, struct wined3d_texture *d, UINT i, const RECT *rd,
                                          struct wined3d_texture *s, UINT j, const RECT *rs, DWORD f, const struct wined3d_blt_fx *fx, int Filter)
{
    LONG x, y, w = rd->right - rd->left, h = rd->bottom - rd->top, sx;
    DWORD dw, *pd;
    c->cBlt++;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++)
        {
            sx = fx && (fx->fx & DDBLTFX_MIRRORLEFTRIGHT) ? w - 1 - x : x;
            dw = s->Bits[(rs->top + y * (rs->bottom - rs->top) / h) * s->cx + rs->left + sx * (rs->right - rs->left) / w];
            pd = &d->Bits[(rd->top + y) * d->cx + rd->left + x];
            if ((f & DDBLT_KEYDESTOVERRIDE) && *pd != fx->dst_color_key.color_space_low_value) continue;
            if ((f & DDBLT_KEYSRCOVERRIDE) && dw == fx->src_color_key.color_space_low_value) continue;
            *pd = dw;
        }
    return DD_OK;
}
static int cChainRefs;
static HRESULT ddraw_surface1_GetAttachedSurface(IDirectDrawSurface *p, DDSCAPS *pc, IDirectDrawSurface **pp)
{
    struct ddraw_surface *s = impl_from_IDirectDrawSurface(p);
    if (!s->complex_array[0]) return DDERR_NOTFOUND;
    *pp = &s->complex_array[0]->IDirectDrawSurface_iface; cChainRefs++;
    return DD_OK;
}
static ULONG ddraw_surface1_Release(IDirectDrawSurface *p) { return --cChainRefs; }
static HRESULT ddraw_surface_blt(struct ddraw_surface *dst_surface, const RECT *dst_rect,
        struct ddraw_surface *src_surface, const RECT *src_rect, DWORD flags, DWORD fill_colour,
        const struct wined3d_blt_fx *fx, enum wined3d_texture_filter_type filter);
static int cRealized;
static BOOL ddraw_realize_palette(struct ddraw *d, struct ddraw_palette *p) { HOST_CHECK(p && p == d->primary->palette); cRealized++; return TRUE; }
#include "ddraw_surface_hal.inc"
static HRESULT ddraw_surface_blt(struct ddraw_surface *d, const RECT *rd, struct ddraw_surface *s, const RECT *rs,
        DWORD f, DWORD c, const struct wined3d_blt_fx *fx, enum wined3d_texture_filter_type t)
{
    return ddraw_surface_hal_blt(d, rd, s, rs, f, c, fx, t);
}

static struct wined3d_device_context Context;
static struct ddraw Ddraw;
static struct ddraw_surface *Surface(DWORD dwCaps, DWORD cx, DWORD cy, struct ddraw_hal_surface *hal)
{
    struct ddraw_surface *s = calloc(1, sizeof(*s));
    s->wined3d_texture = calloc(1, sizeof(*s->wined3d_texture));
    s->wined3d_texture->Bits = calloc(cx * cy, 4); s->wined3d_texture->cx = cx; s->wined3d_texture->cy = cy;
    s->ddraw = &Ddraw; s->hal = hal;
    s->surface_desc.dwWidth = cx; s->surface_desc.dwHeight = cy; s->surface_desc.ddpfPixelFormat = Rgb32;
    s->surface_desc.ddsCaps.dwCaps = dwCaps; s->surface_desc.lPitch = hal ? hal->pitch : cx * 4;
    return s;
}
static void Free(struct ddraw_surface *s)
{
    HOST_CHECK(!s->wined3d_texture->cMapped);
    if (s->hal) ddraw_hal_surface_destroy(s->hal);
    free(s->wined3d_texture->Bits); free(s->wined3d_texture); free(s);
}

static void TestDispatch(void)
{
    struct ddraw_hal *hal = Open(DDCAPS_BLT | DDCAPS_BLTCOLORFILL, 0);
    struct ddraw_surface *v, *w, *m;
    struct wined3d_blt_fx fx = {0};
    RECT all = R(0, 0, 64, 16), half = R(0, 0, 32, 8), out = R(0, 0, 65, 16);
    void *pv;

    Context.cBlt = 0; memset(&Ddraw, 0, sizeof(Ddraw)); Ddraw.immediate_context = &Context;
    v = Surface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY, 64, 16, Off(hal, 64, 16));
    w = Surface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY, 64, 16, Off(hal, 64, 16));
    m = Surface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY, 64, 16, NULL);
    m->wined3d_texture->Bits[0] = 0x11; m->wined3d_texture->Bits[1] = 0x22; m->wined3d_texture->Bits[63] = 0x33;

    Expect("a system surface is uploaded without emulation", ddraw_surface_blt(v, &all, m, &all, DDBLT_WAIT, 0, NULL, 0) == DD_OK && !Context.cBlt &&
           Pixel(v->hal, 0, 0) == 0x11 && Pixel(v->hal, 63, 0) == 0x33);
    Expect("video to video uses the driver", ddraw_surface_blt(w, &all, v, &all, DDBLT_WAIT, 0, NULL, 0) == DD_OK && !Context.cBlt && Drv.cBlt == 1 && Pixel(w->hal, 1, 0) == 0x22);
    memset(m->wined3d_texture->Bits, 0, 64 * 16 * 4);
    Expect("video to system is emulated from a download", ddraw_surface_blt(m, &all, w, &all, DDBLT_WAIT, 0, NULL, 0) == DD_OK && Context.cBlt == 1 && m->wined3d_texture->Bits[63] == 0x33);
    ddraw_surface_blt(w, &all, NULL, NULL, DDBLT_COLORFILL, 0x44, NULL, 0);
    Expect("a fill uses the driver", Drv.cBlt == 2);
    ddraw_surface_blt(m, &all, w, &all, DDBLT_WAIT, 0, NULL, 0);
    Expect("a stale download is not used", m->wined3d_texture->Bits[63] == 0x44);
    Expect("a stretch the driver lacks is emulated", ddraw_surface_blt(w, &all, v, &half, DDBLT_WAIT, 0, NULL, 0) == DD_OK && Context.cBlt == 3 &&
           Pixel(w->hal, 0, 0) == 0x11 && Pixel(w->hal, 1, 1) == 0x11 && Pixel(w->hal, 2, 0) == 0x22);
    ddraw_surface_blt(w, &all, NULL, NULL, DDBLT_COLORFILL, 0x44, NULL, 0);
    fx.src_color_key.color_space_low_value = 0x11;
    Expect("an emulated key blit keeps what the driver drew", ddraw_surface_blt(w, &half, v, &half, DDBLT_KEYSRCOVERRIDE, 0, &fx, 0) == DD_OK &&
           Pixel(w->hal, 0, 0) == 0x44 && Pixel(w->hal, 1, 0) == 0x22 && Pixel(w->hal, 40, 12) == 0x44);
    v->surface_desc.ddckCKSrcBlt.dwColorSpaceLowValue = 0x22; hal->caps |= DDCAPS_COLORKEY; hal->colour_key_caps = DDCKEYCAPS_SRCBLT;
    Context.cBlt = 0;
    Expect("the key of the surface goes to the driver", ddraw_surface_blt(w, &all, v, &all, DDBLT_KEYSRC, 0, NULL, 0) == DD_OK && !Context.cBlt &&
           Pixel(w->hal, 0, 0) == 0x11 && Pixel(w->hal, 1, 0) == 0x22 && Pixel(w->hal, 40, 12) == 0 && Drv.ckSrc.dwColorSpaceLowValue == 0x22);
    fx.fx = DDBLTFX_MIRRORLEFTRIGHT;
    Expect("a mirrored blit is emulated", ddraw_surface_blt(w, &all, v, &all, DDBLT_DDFX, 0, &fx, 0) == DD_OK && Context.cBlt == 1 && Pixel(w->hal, 63, 0) == 0x11);
    fx.dst_color_key.color_space_low_value = 0x11;
    ddraw_surface_blt(w, &half, NULL, NULL, DDBLT_COLORFILL, 0x99, NULL, 0);
    ddraw_surface_blt(w, &all, m, &all, DDBLT_KEYDESTOVERRIDE, 0, &fx, 0);
    Expect("a destination key reads the destination", Pixel(w->hal, 0, 0) == 0x99 && Pixel(w->hal, 63, 0) == 0x44);
    Expect("a bad rectangle is refused", ddraw_surface_blt(w, &out, v, &all, 0, 0, NULL, 0) == DDERR_INVALIDRECT && ddraw_surface_blt(w, &all, v, &out, 0, 0, NULL, 0) == DDERR_INVALIDRECT);
    ddraw_hal_surface_lock(v->hal, NULL, 0, &pv);
    Context.cBlt = 0;
    Expect("a locked surface is not emulated around", ddraw_surface_blt(m, &all, v, &all, 0, 0, NULL, 0) == DDERR_SURFACEBUSY &&
           ddraw_surface_blt(v, &half, m, &all, 0, 0, NULL, 0) == DDERR_SURFACEBUSY && !Context.cBlt);
    ddraw_hal_surface_unlock(v->hal);
    Ddraw.device_state = DDRAW_DEVICE_STATE_LOST;
    Expect("an inactive application draws nothing", ddraw_surface_blt(v, &all, NULL, NULL, DDBLT_COLORFILL, 1, NULL, 0) == DDERR_SURFACELOST &&
           ddraw_surface_blt(m, &all, v, &all, 0, 0, NULL, 0) == DDERR_SURFACELOST && Pixel(v->hal, 0, 0) == 0x11);
    Ddraw.device_state = DDRAW_DEVICE_STATE_OK;
    v->is_lost = 1;
    Expect("a lost surface is not drawn or read", ddraw_surface_blt(v, &all, NULL, NULL, DDBLT_COLORFILL, 1, NULL, 0) == DDERR_SURFACELOST &&
           ddraw_surface_blt(m, &all, v, &all, 0, 0, NULL, 0) == DDERR_SURFACELOST && Pixel(v->hal, 0, 0) == 0x11);
    v->is_lost = 0;
    ddraw_surface_blt(m, &all, v, &all, 0, 0, NULL, 0);
    v->wined3d_texture->Bits[0] = 0x77;
    ddraw_surface_blt(m, &all, v, &all, 0, 0, NULL, 0);
    Expect("a current download is not repeated", m->wined3d_texture->Bits[0] == 0x77);
    Context.cBlt = 0;
    m->surface_desc.ddpfPixelFormat.dwRBitMask ^= 0x1000000; ddraw_surface_blt(v, &all, m, &all, 0, 0, NULL, 0); m->surface_desc.ddpfPixelFormat = Rgb32;
    m->surface_desc.ddpfPixelFormat.dwGBitMask ^= 0x1000000; ddraw_surface_blt(v, &all, m, &all, 0, 0, NULL, 0); m->surface_desc.ddpfPixelFormat = Rgb32;
    m->surface_desc.ddpfPixelFormat.dwBBitMask ^= 0x1000000; ddraw_surface_blt(v, &all, m, &all, 0, 0, NULL, 0); m->surface_desc.ddpfPixelFormat = Rgb32;
    Expect("another channel layout is not uploaded as it is", Context.cBlt == 3);
    Free(v); Free(w); Free(m); ddraw_hal_decref(hal);
    Finish("dispatch leaves nothing behind");
}

static void TestIndexedUpload(void)
{
    struct ddraw_hal *hal = OpenDepth(8, DDCAPS_BLT, 0);
    struct ddraw_surface *v, *m;
    RECT all = R(0, 0, 64, 16);

    Context.cBlt = 0; memset(&Ddraw, 0, sizeof(Ddraw)); Ddraw.immediate_context = &Context;
    v = Surface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY, 64, 16, Off(hal, 64, 16));
    m = Surface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY, 64, 16, NULL);
    v->surface_desc.ddpfPixelFormat = m->surface_desc.ddpfPixelFormat = TestFormat(8);
    m->surface_desc.ddpfPixelFormat.dwFlags = DDPF_PALETTEINDEXED8;
    memset(m->wined3d_texture->Bits, 0x5a, 64);
    Expect("palette indexes are uploaded without emulation", ddraw_surface_blt(v, &all, m, &all, DDBLT_WAIT, 0, NULL, 0) == DD_OK && !Context.cBlt &&
           Pixel(v->hal, 0, 0) == 0x5a && Pixel(v->hal, 63, 0) == 0x5a && Pixel(v->hal, 0, 1) == 0);
    Free(v); Free(m); ddraw_hal_decref(hal);
    Finish("an indexed upload leaves nothing behind");
}

static void TestChain(void)
{
    struct ddraw_hal *hal = Open(DDCAPS_BLT | DDCAPS_BLTCOLORFILL, 0);
    struct ddraw_hal_surface *c[2], *front, *back;
    struct ddraw_surface *f, *b, *s;
    RECT px = R(0, 0, 800, 600);
    BOOL bRotate;
    void *pv;

    Context.cBlt = 0; memset(&Ddraw, 0, sizeof(Ddraw)); Ddraw.immediate_context = &Context;
    ddraw_hal_create_surfaces(hal, &hal->format, DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP, 800, 600, 2, c);
    front = c[0]; back = c[1];
    f = Surface(DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP, 800, 600, front); b = Surface(DDSCAPS_FLIP, 800, 600, back);
    s = Surface(DDSCAPS_SYSTEMMEMORY, 800, 600, NULL);
    f->complex_array[0] = b; b->complex_array[0] = f; Ddraw.primary = f; Ddraw.gdi_surface = f->wined3d_texture;
    Expect("a foreign target is not flipped to", ddraw_surface_hal_flip(f, s, 0, &bRotate) == DDERR_NOTFLIPPABLE && !bRotate && !Drv.cFlip);
    Expect("the next surface is the default target", ddraw_surface_hal_flip(f, NULL, 0, &bRotate) == DD_OK && bRotate && hal->visible == back->handle && !cChainRefs);
    f->hal = back; b->hal = front; Ddraw.gdi_surface = b->wined3d_texture;
    ddraw_hal_surface_lock(front, NULL, 0, &pv);
    Expect("a flip that fails rotates nothing", ddraw_surface_hal_flip(f, b, 0, &bRotate) == DDERR_SURFACEBUSY && !bRotate);
    ddraw_hal_surface_unlock(front);
    ddraw_surface_hal_sync_front(f);
    Expect("an up to date front stays", f->hal == back && Ddraw.gdi_surface == b->wined3d_texture);
    ddraw_hal_show_gdi(hal);
    back->cached = px; f->surface_desc.lPitch = b->surface_desc.lPitch = 0;
    ddraw_surface_hal_sync_front(f);
    Expect("surfaces that changed places have their pitch and no download", f->surface_desc.lPitch == front->pitch && b->surface_desc.lPitch == back->pitch &&
           !ddraw_hal_surface_is_cached(front, &px) && !ddraw_hal_surface_is_cached(back, &px));
    Expect("after a deactivation the desktop surface is in front", f->hal == front && b->hal == back && Ddraw.gdi_surface == f->wined3d_texture);

    ddraw_surface_hal_flip(f, b, 0, &bRotate);
    f->hal = back; b->hal = front; Ddraw.gdi_surface = b->wined3d_texture;
    Lose();
    Expect("restoring puts the desktop surface in front", ddraw_surface_hal_restore(f) == DD_OK && f->hal == front && b->hal == back &&
           Ddraw.gdi_surface == f->wined3d_texture && !ddraw_hal_surface_lost(front) && !ddraw_hal_surface_lost(back) && f->surface_desc.lPitch == front->pitch);
    Expect("restoring twice changes nothing", ddraw_surface_hal_restore(b) == DD_OK && f->hal == front);
    Expect("a system surface needs no restoring", ddraw_surface_hal_restore(s) == DD_OK);
    {
        struct ddraw_palette Palette;
        f->palette = &Palette;
        cRealized = 0;
        Expect("restoring the primary realizes its palette", ddraw_surface_hal_restore(f) == DD_OK && cRealized == 1);
        Expect("restoring another surface does not", ddraw_surface_hal_restore(b) == DD_OK && cRealized == 1);
        f->palette = NULL;
    }
    ChangeMode(16);
    Expect("another mode is the wrong mode for the chain", ddraw_surface_hal_restore(f) == DDERR_WRONGMODE);
    ChangeMode(32);
    f->surface_desc.lPitch = b->surface_desc.lPitch = 0;
    ddraw_surface_hal_restore(f);
    Expect("restored surfaces have their pitch", f->surface_desc.lPitch == front->pitch && b->surface_desc.lPitch == back->pitch && front->pitch);

    f->complex_array[0] = s; s->complex_array[0] = f;
    s->wined3d_texture->Bits[0] = 0x55;
    Drv.cFlip = 0;
    Expect("a chain with a system surface is copied", ddraw_surface_hal_flip(f, NULL, 0, &bRotate) == DD_OK && !bRotate && !Drv.cFlip && Pixel(front, 0, 0) == 0x55);
    Free(b); Free(f); Free(s); ddraw_hal_decref(hal);
    Finish("chains leave nothing behind");
}

static void TestRenderSurfaces(void)
{
    static const DDPIXELFORMAT Depth16 = { sizeof(DDPIXELFORMAT), DDPF_ZBUFFER, 0, {16}, {0}, {0xffff} };
    struct ddraw_hal *hal;
    struct ddraw_hal_surface *t = NULL, *z = NULL, *full = NULL, *none = (PVOID)1;
    struct ddraw_surface *d;
    RECT all = R(0, 0, 64, 16), part = R(8, 4, 16, 8);
    DDPIXELFORMAT f = Depth16;
    void *pv;
    HDC dc;

    dwTestSurfaceCaps = DDSCAPS_3DDEVICE;
    hal = Open(DDCAPS_BLT, 0);
    Expect("a driver without depth buffers is not asked for one", !ddraw_hal_supports(hal, &Depth16, DDSCAPS_ZBUFFER, 0, 64, 16));
    ddraw_hal_decref(hal);
    Finish("a driver without depth buffers leaves nothing behind");
    dwTestSurfaceCaps = DDSCAPS_ZBUFFER;
    hal = Open(DDCAPS_BLT, 0);
    Expect("a driver without render targets is not asked for one", !ddraw_hal_supports(hal, &Rgb32, DDSCAPS_3DDEVICE, 0, 64, 16));
    ddraw_hal_decref(hal);
    Finish("a driver without render targets leaves nothing behind");

    dwTestSurfaceCaps = DDSCAPS_3DDEVICE | DDSCAPS_ZBUFFER | DDSCAPS_TEXTURE;
    hal = Open(DDCAPS_BLT | DDCAPS_BLTDEPTHFILL, 0);
    Expect("render targets have the display format", ddraw_hal_supports(hal, &Rgb32, DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE, 0, 64, 16) &&
           !ddraw_hal_supports(hal, &Depth16, DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE, 0, 64, 16));
    f.dwZBufferBitDepth = 24;
    Expect("depth buffers have a depth format of their own", ddraw_hal_supports(hal, &Depth16, DDSCAPS_ZBUFFER, 0, 64, 16) &&
           ddraw_hal_supports(hal, &f, DDSCAPS_ZBUFFER, 0, 64, 16) && !ddraw_hal_supports(hal, &Rgb32, DDSCAPS_ZBUFFER, 0, 64, 16));
    f.dwZBufferBitDepth = 15;
    Expect("a depth that is no whole number of bytes keeps its route", !ddraw_hal_supports(hal, &f, DDSCAPS_ZBUFFER, 0, 64, 16));

    Expect("a render target lives in video memory", ddraw_hal_create_surfaces(hal, &hal->format, DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE, 64, 16, 1, &t) == DD_OK &&
           (t->caps & DDSCAPS_3DDEVICE) && (t->caps & DDSCAPS_VIDEOMEMORY));
    Expect("a depth buffer lives in video memory", ddraw_hal_create_surfaces(hal, &Depth16, DDSCAPS_ZBUFFER, 64, 16, 1, &z) == DD_OK &&
           (z->caps & DDSCAPS_ZBUFFER) && z->format.dwZBufferBitDepth == 16 && z->pitch >= 128);
    ddraw_hal_surface_lock(t, NULL, 0, &pv);
    Expect("a depth buffer is locked where the card has it", ddraw_hal_surface_lock(z, NULL, 0, &pv) == DD_OK &&
           (BYTE *)pv >= VideoMemory + VISIBLE && (BYTE *)pv < VideoMemory + sizeof(VideoMemory));
    ddraw_hal_surface_unlock(z); ddraw_hal_surface_unlock(t);
    Expect("a depth buffer has no device context", ddraw_hal_surface_get_dc(z, &dc) == DDERR_CANTCREATEDC && !dc && !z->locked);

    d = Surface(DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY, 64, 16, z);
    Expect("the driver fills depth", ddraw_surface_blt(d, &all, NULL, NULL, DDBLT_DEPTHFILL, 0xffff, NULL, 0) == DD_OK && Drv.cBlt == 1 && (Drv.dwBltFlags & DDBLT_DEPTHFILL));
    ddraw_hal_surface_lock(z, NULL, 0, &pv);
    Expect("depth is filled to the edges", ((WORD *)pv)[0] == 0xffff && ((WORD *)pv)[63] == 0xffff && ((WORD *)pv)[64] == 0);
    ddraw_hal_surface_unlock(z);
    hal->caps &= ~DDCAPS_BLTDEPTHFILL;
    Expect("depth the driver cannot fill is written by the processor", ddraw_surface_blt(d, &part, NULL, NULL, DDBLT_DEPTHFILL, 0x1234, NULL, 0) == DD_OK && Drv.cBlt == 1);
    ddraw_hal_surface_lock(z, &part, 0, &pv);
    Expect("only the rectangle is written", ((WORD *)pv)[0] == 0x1234 && ((WORD *)pv)[7] == 0x1234 && ((WORD *)pv)[8] == 0xffff);
    ddraw_hal_surface_unlock(z);

    Lose();
    Expect("a depth buffer comes back in its own format", ddraw_hal_restore_surfaces(&z, 1) == DD_OK && z->format.dwZBufferBitDepth == 16 && !ddraw_hal_surface_lost(z));
    Expect("a render target comes back", ddraw_hal_restore_surfaces(&t, 1) == DD_OK);

    Expect("a depth buffer that does not fit fails", ddraw_hal_create_surfaces(hal, &Depth16, DDSCAPS_ZBUFFER, 64, HEAP_LINES + 1, 1, &none) == DDERR_OUTOFVIDEOMEMORY && !none);
    ddraw_hal_surface_destroy(t);
    ddraw_hal_create_surfaces(hal, &hal->format, DDSCAPS_OFFSCREENPLAIN, 1024, HEAP_LINES - 16, 1, &full);
    Expect("a render target that does not fit fails", full && ddraw_hal_create_surfaces(hal, &hal->format, DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE, 1024, 16, 1, &none) == DDERR_OUTOFVIDEOMEMORY && !none);
    if (full) ddraw_hal_surface_destroy(full);
    Free(d); ddraw_hal_decref(hal);
    dwTestSurfaceCaps = 0;
    Finish("3D surfaces leave nothing behind");
}

static void TestShared(void)
{
    struct ddraw_hal *hal = OpenShared(DDCAPS_BLT | DDCAPS_BLTCOLORFILL, 0);
    struct ddraw_hal_surface *c[3], *none = NULL;
    struct ddraw_surface *f, *b, *o, *m;
    struct wined3d_texture *tf, *tb;
    struct wined3d_blt_fx fx = {0};
    RECT all = R(0, 0, 64, 16), half = R(0, 0, 32, 8);
    HANDLE hOld;
    DWORD dw = 0;
    void *pv;

    Expect("the kernel object is the one of wined3d", hal && hal->object == pOwner->object && Drv.cEnable == 1 && hal->usable && hal->width == 800);
    Context.cBlt = 0; memset(&Ddraw, 0, sizeof(Ddraw)); Ddraw.immediate_context = &Context;
    Expect("a chain comes from wined3d", ddraw_hal_create_surfaces(hal, &hal->format, DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX | DDSCAPS_FRONTBUFFER,
           800, 600, 2, c) == DD_OK && cChains == 1 && c[0]->handle == pOwner->gdi && hal->gdi == c[0]->handle && hal->visible == hal->gdi && c[0]->pitch > 0 && c[1]->handle);
    f = Surface(DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP, 800, 600, c[0]); b = Surface(DDSCAPS_FLIP, 800, 600, c[1]);
    o = Surface(DDSCAPS_OFFSCREENPLAIN, 64, 16, Off(hal, 64, 16)); m = Surface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY, 64, 16, NULL);
    f->complex_array[0] = b; b->complex_array[0] = f; Ddraw.primary = f; tf = f->wined3d_texture; tb = b->wined3d_texture;
    ddraw_hal_surface_attach(f->hal, tf);
    ddraw_hal_surface_attach(b->hal, tb);
    Expect("3D draws on the same surfaces", cAttaches == 2 && LastAttach[0].pTexture == tf && LastAttach[0].i == 0 && LastAttach[1].pTexture == tb &&
           LastAttach[1].i == 1 && LastAttach[0].pChain == LastAttach[1].pChain);
    ddraw_hal_surface_attach(o->hal, o->wined3d_texture);
    cSyncs = 0;

    ddraw_hal_surface_fill(b->hal, &all, 0x42, TRUE);
    Expect("a fill waits for 3D and replaces its copy", Synced(1, tb, TRUE, NULL, 0));
    Expect("a copy waits for both surfaces", ddraw_hal_surface_copy(o->hal, &all, b->hal, &all, NULL, TRUE) == DD_OK && Synced(2, b->wined3d_texture, FALSE, o->wined3d_texture, TRUE));
    ddraw_hal_surface_lock(b->hal, NULL, DDLOCK_READONLY, &pv); ddraw_hal_surface_unlock(b->hal);
    Expect("a read lock keeps the copy", Synced(1, tb, FALSE, NULL, 0));
    ddraw_hal_surface_lock(b->hal, NULL, 0, &pv); ddraw_hal_surface_unlock(b->hal);
    Expect("a write lock drops the copy", Synced(1, tb, TRUE, NULL, 0));
    ddraw_hal_surface_write(b->hal, &half, m->wined3d_texture->Bits, 64 * 4, NULL, FALSE);
    Expect("an upload drops the copy", Synced(1, tb, TRUE, NULL, 0));
    ddraw_hal_surface_read(b->hal, &half, m->wined3d_texture->Bits, 64 * 4);
    Expect("a download keeps the copy", Synced(1, tb, FALSE, NULL, 0));

    fx.fx = DDBLTFX_MIRRORLEFTRIGHT;
    Expect("wined3d draws what the driver cannot, without copies in between", ddraw_surface_blt(o, &all, b, &all, DDBLT_DDFX, 0, &fx, 0) == DD_OK && Context.cBlt == 1 &&
           Synced(1, o->wined3d_texture, FALSE, NULL, 0) && !ddraw_hal_surface_is_cached(b->hal, &all));
    Expect("video to system goes through wined3d", ddraw_surface_blt(m, &all, b, &all, DDBLT_WAIT, 0, NULL, 0) == DD_OK && Context.cBlt == 2 && cSyncs == 0);
    Expect("system to video is still uploaded at once", ddraw_surface_blt(o, &all, m, &all, DDBLT_WAIT, 0, NULL, 0) == DD_OK && Context.cBlt == 2);
    cSyncs = 0;

    ddraw_hal_set_exclusive(hal, TRUE);
    Expect("wined3d flips", ddraw_hal_surface_flip(c[0], c[1], 0, TRUE) == DD_OK && cChainFlips == 1 && hal->visible == c[1]->handle && Synced(2, tf, FALSE, tb, FALSE));
    Drv.cStillDrawing = 1;
    Expect("a flip can refuse to wait", ddraw_hal_surface_flip(c[1], c[0], 0, FALSE) == DDERR_WASSTILLDRAWING && hal->visible == c[1]->handle);
    Drv.cStillDrawing = 0;
    Expect("another surface is no flip target", ddraw_hal_surface_flip(c[1], o->hal, 0, TRUE) == DDERR_UNSUPPORTED);
    cAttaches = 0;
    ddraw_surface_hal_sync_front(f);
    Expect("textures follow the exchanged buffers", f->hal == c[1] && b->hal == c[0] && cAttaches == 2 && f->hal->texture == tf && b->hal->texture == tb &&
           ((LastAttach[0].pTexture == tf && LastAttach[0].i == 1 && LastAttach[1].i == 0) || (LastAttach[0].pTexture == tb && LastAttach[0].i == 0 && LastAttach[1].i == 1)));
    ddraw_hal_show_gdi(hal);
    Expect("wined3d shows the desktop", cShowDesktop == 1 && hal->visible == hal->gdi && !Pdev.pDirectDraw->pVisible);
    ddraw_surface_hal_sync_front(f);

    ddraw_hal_surface_flip(c[0], c[1], 0, TRUE);
    hOld = c[1]->handle;
    Lose();
    wined3d_xddm_device_refresh((struct xddm_device *)pOwner, &dw);
    Expect("a mode change seen by wined3d is seen here", dw == 6 && ddraw_hal_refresh(hal) && hal->visible == hal->gdi && hal->exclusive && Drv.cExclusive == 1);
    Expect("wined3d restores the chain", ddraw_hal_surface_lost(c[1]) && ddraw_hal_restore_surfaces(c, 2) == DD_OK && cChainRestores == 1 && c[1]->handle == hOld &&
           !ddraw_hal_surface_lost(c[0]) && !ddraw_hal_surface_lost(c[1]));
    ddraw_hal_surface_flip(c[c[1]->handle == hal->visible], c[c[0]->handle == hal->visible], 0, TRUE);
    Expect("a mode change is handled once", hal->visible != hal->gdi && ddraw_hal_refresh(hal) && hal->visible != hal->gdi);
    ddraw_hal_show_gdi(hal);
    Pdev.pDirectDraw->ddHalInfo.ddCaps.dwCaps2 = DDCAPS2_NONLOCALVIDMEM | DDCAPS2_NONLOCALVIDMEMCAPS;
    Pdev.pDirectDraw->cAgpHeaps = 1;
    Expect("AGP memory is offered where textures use it", hal_query(hal) && hal->caps2 == DDCAPS2_NONLOCALVIDMEM && hal_query(pOwner) && !pOwner->caps2);
    Pdev.pDirectDraw->cAgpHeaps = 0;
    Expect("AGP memory needs a heap", hal_query(hal) && !hal->caps2);
    ddraw_hal_set_exclusive(hal, FALSE);

    Expect("a chain that does not fit is not created", ddraw_hal_create_surfaces(hal, &hal->format, DDSCAPS_OFFSCREENPLAIN, 1024, HEAP_LINES + 1, 1, &none) ==
           DDERR_OUTOFVIDEOMEMORY && !none && cChains == 2);
    Free(b); Free(f); Free(o); Free(m);
    Expect("the next primary can be created", !cChains && !hal->gdi && ddraw_hal_create_surfaces(hal, &hal->format, DDSCAPS_PRIMARYSURFACE, 800, 600, 1, &none) == DD_OK);
    ddraw_hal_surface_destroy(none);
    CloseShared(hal);
    Finish("shared surfaces leave nothing behind");
}

int main(void)
{
    TestShared();
    TestDispatch();
    TestIndexedUpload();
    TestChain();
    TestNoHal();
    TestRenderSurfaces();
    TestDraw();
    TestTransfer();
    TestDepth(32, D3DDDIFMT_X8R8G8B8);
    TestDepth(24, D3DDDIFMT_R8G8B8);
    TestDepth(16, D3DDDIFMT_R5G6B5);
    TestDepth(15, D3DDDIFMT_X1R5G5B5);
    TestIndexedFlags();
    TestFlipping();
    TestServices();
    TestDepth(8, D3DDDIFMT_P8);
    return HOST_CHECK_DONE();
}
