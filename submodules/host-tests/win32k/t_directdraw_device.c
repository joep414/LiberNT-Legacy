/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DirectDraw state follows the display driver instance it belongs to
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/pdevobj.c"
#define DbgDefaultChannel DbgDefaultChannelDdobj
#include "subsystems/win/win32k/gdi/eng/ddobj.c"
#undef DbgDefaultChannel
#include <hostrt.h>

typedef struct _TEST_LOCK
{
    LONG Held;
    BOOLEAN Device;
} TEST_LOCK, *PTEST_LOCK;

enum { Wddm, Bitmaps, DirectDraw };

static TEST_LOCK DeviceLocks[2] = { { 0, TRUE }, { 0, TRUE } }, PointerLocks[2];
static ULONG cHeaps, cCalls, iFailCall, cDeclareFirst, cDeclareSecond;
static PVIDEOMEMORY pvmSeen;
static BOOL bConvert = TRUE, bAssert = TRUE;
static char Log[256];
static LDEVOBJ Display = { .ldevtype = LDEV_DEVICE_DISPLAY }, Meta = { .ldevtype = LDEV_DEVICE_META };
static LIST_ENTRY aBitmap[2];
static GDI_HANDLE_TABLE Table;
PGDI_HANDLE_TABLE GdiHandleTable = &Table;
PMDEVOBJ gpmdev;
HSURF gahsurfHatch[HS_DDI_MAX];
DRVFN gPanDispDrvFn[1];
ULONG gPanDispDrvCount;

static ULONG Owned(BOOLEAN Device)
{
    PTEST_LOCK Locks = Device ? DeviceLocks : PointerLocks;

    return (Locks[0].Held != 0) + (Locks[1].Held != 0);
}

static VOID Note(const char *What)
{
    char Entry[48];

    snprintf(Entry, sizeof(Entry), "%s %u;", What, Owned(TRUE));
    strcat(Log, Entry);
}

VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE hsem)
{
    PTEST_LOCK Lock = (PTEST_LOCK)hsem;

    HOST_CHECK_MSG(!Lock->Device || Owned(FALSE) == 0, "a device lock is taken while a pointer lock is owned");
    Lock->Held++;
}

VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE hsem)
{
    PTEST_LOCK Lock = (PTEST_LOCK)hsem;

    HOST_CHECK(Lock->Held > 0);
    Lock->Held--;
}

BOOL APIENTRY EngIsSemaphoreOwnedByCurrentThread(HSEMAPHORE hsem)
{
    return ((PTEST_LOCK)hsem)->Held != 0;
}

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }

BOOLEAN VIDMEM_bInitializeHeap(PVIDEOMEMORY pvm, LONG lDisplayPitch)
{
    HOST_CHECK(lDisplayPitch == 4096);
    if (pvm->fpStart == 0)
    {
        pvm->dwFlags |= VIDMEM_HEAPDISABLED;
        return FALSE;
    }
    cHeaps++;
    pvm->dwFlags |= VIDMEM_ISHEAP;
    return TRUE;
}

VOID VIDMEM_vDeleteHeap(PVIDEOMEMORY pvm)
{
    if (pvm->dwFlags & VIDMEM_ISHEAP)
        cHeaps--;
}

ULONG DEVBMP_cConvertAllToDib(PPDEVOBJ ppdev)
{
    HOST_CHECK(EngIsSemaphoreOwnedByCurrentThread(ppdev->hsemDevLock));
    HOST_CHECK(Owned(FALSE) == 0);
    Note("convert");
    return bConvert ? 0 : 1;
}

VOID DDRAW_vLoseSurfaces(PPDEVOBJ ppdev)
{
    HOST_CHECK(EngIsSemaphoreOwnedByCurrentThread(ppdev->hsemDevLock));
    if (ppdev->pDirectDraw != NULL)
        Note("lose");
}

static BOOL APIENTRY GetDirectDrawInfo(DHPDEV dhpdev, DD_HALINFO *pHalInfo, DWORD *pdwNumHeaps, VIDEOMEMORY *pvmList,
                                       DWORD *pdwNumFourCCCodes, DWORD *pdwFourCC)
{
    HOST_CHECK(dhpdev == (DHPDEV)0x1234);
    HOST_CHECK(pHalInfo->dwSize == 0);
    if (++cCalls == iFailCall)
        return FALSE;
    pHalInfo->dwSize = sizeof(*pHalInfo);
    pHalInfo->vmiData.lDisplayPitch = 4096;
    *pdwNumHeaps = pvmList ? cDeclareSecond : cDeclareFirst;
    *pdwNumFourCCCodes = 1;
    if (pvmList)
    {
        RtlZeroMemory(pvmList, 2 * sizeof(*pvmList));
        pvmList[0].fpStart = 0x1000;
        pvmSeen = pvmList;
    }
    if (pdwFourCC)
        pdwFourCC[0] = 0x32595559;
    return TRUE;
}

static BOOL APIENTRY AssertMode(DHPDEV dhpdev, BOOL bEnable)
{
    Note("mode off");
    return bAssert;
}

static VOID APIENTRY CompletePDEV(DHPDEV dhpdev, HDEV hdev)
{
    Note("complete");
}

static VOID Device(PPDEVOBJ ppdev)
{
    RtlZeroMemory(ppdev, sizeof(*ppdev));
    ppdev->pldev = &Display;
    ppdev->dhpdev = (DHPDEV)0x1234;
    ppdev->pfn.GetDirectDrawInfo = GetDirectDrawInfo;
    InitializeListHead(&ppdev->DeviceBitmapList);
    cCalls = iFailCall = 0;
    cDeclareFirst = cDeclareSecond = 2;
}

static VOID TestAttach(VOID)
{
    PDEVOBJ a, b;
    PENGDIRECTDRAW pdd;
    LONG Allocations = HostPoolAllocations - HostPoolFrees;
    ULONG n;

    Device(&a);
    Device(&b);
    DDRAW_vAttachDevice(&a);
    pdd = a.pDirectDraw;
    HOST_CHECK_MSG(pdd != NULL && cCalls == 2 && pdd->cHeaps == 2 && pdd->cFourCC == 1, "the driver describes its heaps in two calls");
    HOST_CHECK_MSG(pdd != NULL && pdd->pvmList == pvmSeen && cHeaps == 1, "the driver allocates from the list it filled");
    HOST_CHECK_MSG(pdd != NULL && pdd->ddGlobal.dhpdev == a.dhpdev && pdd->ppdev == &a, "the callbacks get the driver's device");
    a.dhpdev = NULL;
    DDRAW_vExchangeDevices(&a, &b);
    HOST_CHECK_MSG(a.pDirectDraw == NULL && b.pDirectDraw == pdd && pdd->ppdev == &b, "the state follows the driver instance");
    DDRAW_vDetachDevice(&a);
    DDRAW_vDetachDevice(&b);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Allocations && cHeaps == 0 && b.pDirectDraw == NULL,
                   "detaching frees everything");

    Device(&a);
    a.pfn.GetDirectDrawInfo = NULL;
    DDRAW_vAttachDevice(&a);
    HOST_CHECK_MSG(a.pDirectDraw == NULL, "a driver without DirectDraw has no state");
    Device(&a);
    a.pldev = &Meta;
    DDRAW_vAttachDevice(&a);
    HOST_CHECK_MSG(a.pDirectDraw == NULL && cCalls == 0, "the desktop of several displays has no state");
    Device(&a);
    a.dwAccelerationLevel = 3;
    DDRAW_vAttachDevice(&a);
    HOST_CHECK_MSG(a.pDirectDraw == NULL && cCalls == 0, "acceleration level 3 disables DirectDraw");
    for (n = 1; n <= 2; n++)
    {
        Device(&a);
        iFailCall = n;
        DDRAW_vAttachDevice(&a);
        HOST_CHECK_MSG(a.pDirectDraw == NULL && HostPoolAllocations - HostPoolFrees == Allocations && cHeaps == 0,
                       "a driver that fails call %u has no state", n);
    }
    for (n = 0; n < 3; n++)
    {
        Device(&a);
        HostPoolFailAfter = n;
        DDRAW_vAttachDevice(&a);
        HostPoolFailAfter = -1;
        HOST_CHECK_MSG(a.pDirectDraw == NULL && HostPoolAllocations - HostPoolFrees == Allocations && cHeaps == 0,
                       "allocation %u failing leaves no state", n);
    }
    Device(&a);
    cDeclareSecond = 9;
    DDRAW_vAttachDevice(&a);
    HOST_CHECK_MSG(a.pDirectDraw != NULL && a.pDirectDraw->cHeaps == 2, "a driver cannot declare more heaps than it asked for");
    DDRAW_vDetachDevice(&a);
    Device(&a);
    cDeclareFirst = cDeclareSecond = 0x10000;
    DDRAW_vAttachDevice(&a);
    HOST_CHECK_MSG(a.pDirectDraw == NULL && HostPoolAllocations - HostPoolFrees == Allocations, "an absurd heap count is refused");
}

static VOID Prepare(PPDEVOBJ ppdev, ULONG i, ULONG Kind)
{
    Device(ppdev);
    ppdev->hsemDevLock = (HSEMAPHORE)&DeviceLocks[i];
    ppdev->hsemPointer = (HSEMAPHORE)&PointerLocks[i];
    ppdev->pfn.AssertMode = AssertMode;
    ppdev->pfn.CompletePDEV = CompletePDEV;
    if (Kind == Bitmaps)
    {
        ppdev->pfn.CreateDeviceBitmap = (PFN_DrvCreateDeviceBitmap)ppdev;
        ppdev->DeviceBitmapList.Flink = ppdev->DeviceBitmapList.Blink = &aBitmap[i];
    }
    if (Kind == DirectDraw)
        DDRAW_vAttachDevice(ppdev);
    else
        ppdev->pfn.GetDirectDrawInfo = NULL;
    Log[0] = 0;
}

static VOID Disable(const char *Case, ULONG Kind, BOOL bExpected, const char *Expected, FLONG flExpected)
{
    PDEVOBJ a;
    BOOL bResult;

    Prepare(&a, 0, Kind);
    bResult = PDEVOBJ_bDisableDisplay(&a);
    HOST_CHECK_MSG(bResult == bExpected, "%s: returned %d", Case, bResult);
    HOST_CHECK_MSG(strcmp(Log, Expected) == 0, "%s: %s", Case, Log);
    HOST_CHECK_MSG(a.flFlags == flExpected, "%s: flags %x", Case, a.flFlags);
    HOST_CHECK_MSG(Owned(TRUE) == 0 && Owned(FALSE) == 0, "%s: locks left owned", Case);
    InitializeListHead(&a.DeviceBitmapList);
    DDRAW_vDetachDevice(&a);
}

static VOID Exchange(const char *Case, ULONG Kind, ULONG Kind2, BOOL bExpected, const char *Expected)
{
    PDEVOBJ a, b;
    SURFACE SurfaceA = { 0 }, SurfaceB = { 0 };
    PENGDIRECTDRAW pdd, pdd2;
    BOOL bResult;

    Prepare(&a, 0, Kind);
    Prepare(&b, 1, Kind2);
    a.pSurface = &SurfaceA;
    b.pSurface = &SurfaceB;
    pdd = a.pDirectDraw;
    pdd2 = b.pDirectDraw;
    a.hpalRealized = b.hpalRealized = (HPALETTE)&a;
    bResult = PDEVOBJ_bDynamicModeChange(&a, &b);
    HOST_CHECK_MSG(bResult == bExpected, "%s: returned %d", Case, bResult);
    HOST_CHECK_MSG(strcmp(Log, Expected) == 0, "%s: %s", Case, Log);
    HOST_CHECK_MSG(Owned(TRUE) == 0 && Owned(FALSE) == 0, "%s: locks left owned", Case);
    HOST_CHECK_MSG(a.pDirectDraw == (bExpected ? pdd2 : pdd) && b.pDirectDraw == (bExpected ? pdd : pdd2), "%s: DirectDraw state", Case);
    HOST_CHECK_MSG(a.pSurface == (bExpected ? &SurfaceB : &SurfaceA), "%s: surfaces", Case);
    HOST_CHECK_MSG(a.hpalRealized == (bExpected ? NULL : (HPALETTE)&a) && b.hpalRealized == a.hpalRealized, "%s: realized palette", Case);
    InitializeListHead(&a.DeviceBitmapList);
    InitializeListHead(&b.DeviceBitmapList);
    DDRAW_vDetachDevice(&a);
    DDRAW_vDetachDevice(&b);
}

int main(void)
{
    TestAttach();
    Disable("a WDDM display is disabled without its device lock", Wddm, TRUE, "mode off 0;", PDEV_DISABLED);
    Disable("device bitmaps leave video memory before the mode is reset", Bitmaps, TRUE, "convert 1;mode off 1;", PDEV_DISABLED);
    Disable("DirectDraw surfaces are lost before the mode is reset", DirectDraw, TRUE, "lose 1;mode off 1;", PDEV_DISABLED);
    Exchange("WDDM displays change mode without their device locks", Wddm, Wddm, TRUE, "complete 0;complete 0;");
    Exchange("device bitmaps are saved under both device locks", Bitmaps, Bitmaps, TRUE, "convert 2;convert 2;complete 2;complete 2;");
    Exchange("DirectDraw moves under both device locks", DirectDraw, DirectDraw, TRUE, "lose 2;lose 2;complete 2;complete 2;");
    Exchange("an XDDM display replaces a WDDM display under both device locks", Wddm, DirectDraw, TRUE, "lose 2;complete 2;complete 2;");
    Exchange("a WDDM display replaces an XDDM display under both device locks", DirectDraw, Wddm, TRUE, "lose 2;complete 2;complete 2;");
    bConvert = FALSE;
    Disable("a display whose bitmaps cannot be saved stays enabled", Bitmaps, FALSE, "convert 1;", 0);
    Exchange("displays whose bitmaps cannot be saved are not exchanged", Wddm, Bitmaps, FALSE, "convert 2;");
    bConvert = TRUE;
    bAssert = FALSE;
    Disable("a driver may refuse to reset the mode", Bitmaps, FALSE, "convert 1;mode off 1;", 0);
    return HOST_CHECK_DONE();
}
