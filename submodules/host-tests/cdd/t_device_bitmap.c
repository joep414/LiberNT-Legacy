/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A bitmap of at least the size of the screen is kept in spare video memory, all others stay with GDI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include "subsystems/win/win32k/drivers/displays/cdd/redirection.c"
#include <hostrt.h>

#define BITMAP ((HBITMAP)(ULONG_PTR)0x1234)

static ULONG TheBits[32 * 32];
static ULONG Creates, Destroys, Deletes, Allocations;
static BOOL IoctlFails, SurfaceFails, ModifyFails;
static ULONG BadPitch;
static FLONG Hooks, SurfaceFlags;
static DHSURF Handle;

VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Semaphore) { (void)Semaphore; }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE Semaphore) { (void)Semaphore; }
VOID APIENTRY EngDeleteSemaphore(HSEMAPHORE Semaphore) { (void)Semaphore; HOST_CHECK_MSG(FALSE, "the device outlives its bitmaps"); }
PVOID APIENTRY EngAllocMem(ULONG Flags, ULONG Size, ULONG Tag) { (void)Flags; Allocations++; return ExAllocatePoolZero(PagedPool, Size, Tag); }
VOID APIENTRY EngFreeMem(PVOID Memory) { Allocations--; ExFreePool(Memory); }

HBITMAP APIENTRY
EngCreateRedirectionDeviceBitmap(DHSURF dhsurf, SIZEL sizl, ULONG iFormatCompat)
{
    (void)dhsurf; (void)sizl; (void)iFormatCompat;
    HOST_CHECK_MSG(FALSE, "a picture is no window surface");
    return NULL;
}

HBITMAP APIENTRY
EngCreateDeviceBitmap(DHSURF dhsurf, SIZEL sizl, ULONG iFormatCompat)
{
    HOST_CHECK(dhsurf != NULL && sizl.cx >= 16 && sizl.cy >= 8 && iFormatCompat == BMF_32BPP);
    Handle = dhsurf;
    return SurfaceFails ? NULL : BITMAP;
}

BOOL APIENTRY
EngDeleteSurface(HSURF hsurf)
{
    HOST_CHECK(hsurf == (HSURF)BITMAP);
    Deletes++;
    return TRUE;
}

BOOL APIENTRY
EngModifySurface(HSURF hsurf, HDEV hdev, FLONG flHooks, FLONG flSurface, DHSURF dhsurf,
                 PVOID pvScan0, LONG lDelta, PVOID pvReserved)
{
    HOST_CHECK(hsurf == (HSURF)BITMAP && hdev == (HDEV)(ULONG_PTR)0x77 && dhsurf == Handle && pvReserved == NULL);
    HOST_CHECK(pvScan0 == TheBits && lDelta == 32 * sizeof(ULONG));
    Hooks = flHooks;
    SurfaceFlags = flSurface;
    return !ModifyFails;
}

DWORD APIENTRY
EngDeviceIoControl(HANDLE Driver, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    PDXGK_REDIRECTION_SURFACE_CREATE Create = Out;
    DXGK_REDIRECTION_SURFACE_DESTROY *Destroy = In;

    (void)Driver;
    *Returned = 0;
    switch (Code)
    {
        case IOCTL_VIDEO_DXGK_CREATE_REDIRECTION_SURFACE:
            HOST_CHECK(OutSize == sizeof(*Create) && Create->Flags == DXGK_REDIRECTION_SURFACE_PICTURE);
            Creates++;
            if (IoctlFails)
                return 1;
            Create->Flags = 0;
            Create->Pitch = BadPitch ? BadPitch : 32 * sizeof(ULONG);
            Create->AllocationBytes = sizeof(TheBits);
            Create->AllocationHandle = 0x40000040;
            Create->ResourceHandle = 0x40000002;
            Create->GlobalShare = 0;
            Create->CpuAddress = (ULONGLONG)(ULONG_PTR)TheBits;
            *Returned = sizeof(*Create);
            return 0;

        case IOCTL_VIDEO_DXGK_DESTROY_REDIRECTION_SURFACE:
            HOST_CHECK(InSize == sizeof(*Destroy) && Destroy->AllocationHandle == 0x40000040 &&
                       Destroy->ResourceHandle == 0x40000002 && Destroy->GlobalShare == 0);
            Destroys++;
            return 0;
    }
    HOST_CHECK_MSG(FALSE, "unexpected IOCTL %x", (unsigned)Code);
    return 1;
}

static HBITMAP
Create(PRCDD_PDEV ppdev, LONG cx, LONG cy, ULONG Format)
{
    SIZEL Size = { cx, cy };

    Creates = Destroys = Deletes = 0;
    Hooks = SurfaceFlags = (FLONG)~0u;
    Handle = NULL;
    memset(TheBits, 0xFF, sizeof(TheBits));
    return RcddCreateDeviceBitmap((DHPDEV)ppdev, Size, Format);
}

int main(void)
{
    static const struct { LONG cx, cy; ULONG Format; } Left[] =
    {
        { 15, 8, BMF_32BPP }, { 16, 7, BMF_32BPP }, { 1, 1, BMF_32BPP }, { 16, 8, BMF_16BPP }, { 16, 8, BMF_8BPP }, { 0, 8, BMF_32BPP },
        { -16, 8, BMF_32BPP },
    };
    RCDD_PDEV Pdev;
    ULONG i;

    RtlZeroMemory(&Pdev, sizeof(Pdev));
    InitializeListHead(&Pdev.RedirectionBitmapList);
    Pdev.hDevEng = (HDEV)(ULONG_PTR)0x77;
    Pdev.ScreenWidth = 16;
    Pdev.ScreenHeight = 8;
    Pdev.RedirectionPdevRetired = TRUE;

    HOST_CHECK_MSG(Create(&Pdev, 16, 8, BMF_32BPP) == BITMAP, "a bitmap of the size of the screen is kept");
    HOST_CHECK_MSG(Hooks == 0 && SurfaceFlags == 0, "GDI draws in it directly (hooks %x, flags %x)", (unsigned)Hooks, (unsigned)SurfaceFlags);
    for (i = 0; i < 32 * 8 && TheBits[i] == 0; i++);
    HOST_CHECK_MSG(i == 32 * 8, "a new bitmap shows nothing of its former content");
    RcddDeleteDeviceBitmap(Handle);
    HOST_CHECK(Destroys == 1 && Deletes == 0 && Allocations == 0 && Pdev.RedirectionBitmapCount == 0);

    HOST_CHECK_MSG(Create(&Pdev, 20, 9, BMF_32BPP) == BITMAP, "a larger bitmap is kept");
    RcddDeleteDeviceBitmap(Handle);

    for (i = 0; i < RTL_NUMBER_OF(Left); i++)
    {
        HOST_CHECK_MSG(Create(&Pdev, Left[i].cx, Left[i].cy, Left[i].Format) == NULL && Creates == 0,
                       "%ldx%ld format %lu stays with GDI at no cost", (long)Left[i].cx, (long)Left[i].cy, (unsigned long)Left[i].Format);
    }

    IoctlFails = TRUE;
    HOST_CHECK_MSG(Create(&Pdev, 16, 8, BMF_32BPP) == NULL && Creates == 1 && Destroys == 0 && Allocations == 0, "without room GDI makes the bitmap");
    IoctlFails = FALSE;
    BadPitch = 4;
    HOST_CHECK_MSG(Create(&Pdev, 16, 8, BMF_32BPP) == NULL && Destroys == 1 && Allocations == 0, "a pitch below a row is refused");
    BadPitch = 0;
    SurfaceFails = TRUE;
    HOST_CHECK_MSG(Create(&Pdev, 16, 8, BMF_32BPP) == NULL && Destroys == 1 && Allocations == 0, "a failed surface leaves nothing behind");
    SurfaceFails = FALSE;
    ModifyFails = TRUE;
    HOST_CHECK_MSG(Create(&Pdev, 16, 8, BMF_32BPP) == NULL && Destroys == 1 && Deletes == 1 && Allocations == 0, "an unusable surface leaves nothing behind");
    ModifyFails = FALSE;

    Pdev.DxgkAdapter = (struct _RCDD_DXGK_ADAPTER *)(ULONG_PTR)0x10;
    HOST_CHECK_MSG(Create(&Pdev, 16, 8, BMF_32BPP) == NULL && Creates == 0, "a display-only driver is not asked");
    HOST_CHECK(Create(NULL, 16, 8, BMF_32BPP) == NULL);
    RcddDeleteDeviceBitmap(NULL);
    return HOST_CHECK_DONE();
}
