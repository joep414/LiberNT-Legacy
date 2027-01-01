/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The DirectDraw and Direct3D calls of a 32-bit program reach the kernel converted, and their results return
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_LEAN_AND_MEAN
#include <stdarg.h>
#include <string.h>
#include <sys/mman.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winternl.h>
#include <objbase.h>
#include <initguid.h>
#include <winddi.h>
#include <d3dhal.h>
#include <ddrawint.h>
#include <d3dnthal.h>
#include <d3dkmthk.h>
#include <prntfont.h>
#include <ntgdityp.h>
#include <psdk/ntgdi.h>
#include <hostcheck.h>

#include "wow64_ddraw_helpers.h"

#define ARENA_SIZE 0x100000
#define HIGH_HANDLE 0xF0000123u
#define KERNEL_POINTER ((void *)0xFFFF800012345678ULL)

static BYTE *Arena;
static SIZE_T ArenaUsed;
static BYTE Temp[0x20000];
static BOOL AllocationFails;
static SIZE_T TempAsked;
static UINT Args[11];

static struct
{
    unsigned int Calls;
    DWORD Result;
    HRESULT hr;
    HANDLE Handles[4];
    BOOL Flag;
    DWORD Number;
    const void *Pointers[2];
    DDSURFACEDESC Desc;
    DD_SURFACE_GLOBAL Global[3];
    DD_SURFACE_LOCAL Local[3];
    DD_SURFACE_MORE More[3];
    HANDLE Old[3];
    union
    {
        DD_CREATESURFACEDATA Create;
        DD_CANCREATESURFACEDATA CanCreate;
        DD_BLTDATA Blt;
        DD_LOCKDATA Lock;
        DD_FLIPDATA Flip;
        DD_SETCOLORKEYDATA Key;
        DD_GETBLTSTATUSDATA Status;
        DD_WAITFORVERTICALBLANKDATA Wait;
        DD_GETAVAILDRIVERMEMORYDATA Memory;
        DD_SETEXCLUSIVEMODEDATA Exclusive;
        DD_FLIPTOGDISURFACEDATA ToGdi;
        DD_UPDATEOVERLAYDATA Overlay;
        DD_SETOVERLAYPOSITIONDATA Position;
        DD_GETDRIVERINFODATA Info;
        D3DNTHAL_CONTEXTCREATEI Context;
        D3DNTHAL_CONTEXTDESTROYDATA Destroy;
        D3DNTHAL_DRAWPRIMITIVES2DATA Draw;
    };
    DWORD Heaps, Formats, FourCCs, HalSize;
    BOOL Swaps, Pattern, Stale;
    HRESULT In;
    DWORD Line;
    DD_HALINFO Hal;
    D3DNTHAL_GLOBALDRIVERDATA Driver;
    DDSURFACEDESC Format;
    VIDEOMEMORY Heap;
    D3DNTHAL_VALIDATETEXTURESTAGESTATEDATA Validate;
} Kernel;

static void Fill(void *p, SIZE_T Size)
{
    SIZE_T i;

    for (i = 0; i < Size; i++)
        ((BYTE *)p)[i] = (BYTE)(i * 37 + 11) | 1;
}

void * WINAPI Wow64AllocateTemp(SIZE_T Size)
{
    TempAsked = Size;
    memset(Temp, 0xA5, sizeof(Temp));
    return AllocationFails || Size > sizeof(Temp) ? NULL : Temp;
}

DWORD APIENTRY NtGdiDdCreateSurface(HANDLE hDirectDraw, HANDLE *phOld, DDSURFACEDESC *pDesc, DD_SURFACE_GLOBAL *pGlobal,
                                    DD_SURFACE_LOCAL *pLocal, DD_SURFACE_MORE *pMore, DD_CREATESURFACEDATA *pData, HANDLE *phNew)
{
    DWORD i;

    Kernel.Calls++;
    Kernel.Handles[0] = hDirectDraw;
    Kernel.Desc = *pDesc;
    Kernel.Create = *pData;
    for (i = 0; i < pData->dwSCnt && i < 3; i++)
    {
        Kernel.Old[i] = phOld[i];
        Kernel.Stale |= phNew[i] != NULL;
        Kernel.Global[i] = pGlobal[i];
        Kernel.Local[i] = pLocal[i];
        Kernel.More[i] = pMore[i];
    }
    if (Kernel.Result != DDHAL_DRIVER_HANDLED)
        return Kernel.Result;
    pData->ddRVal = Kernel.hr;
    for (i = 0; i < pData->dwSCnt && Kernel.hr == DD_OK; i++)
    {
        pGlobal[i].fpVidMem = 0x123000 + i;
        pGlobal[i].lPitch = -1024 - (LONG)i;
        pGlobal[i].dwUserMemSize = 0x9000 + i;
        pGlobal[i].fpHeapOffset = 0x4560 + i;
        pLocal[i].ddsCaps.dwCaps = 0x5000 + i;
        pMore[i].ddsCapsEx.dwCaps4 = 0x6000 + i;
        phNew[i] = UlongToHandle(0xE0000000 + i);
    }
    return Kernel.Result;
}

DWORD APIENTRY NtGdiDdCreateD3DBuffer(HANDLE hDirectDraw, HANDLE *phOld, DDSURFACEDESC *pDesc, DD_SURFACE_GLOBAL *pGlobal,
                                      DD_SURFACE_LOCAL *pLocal, DD_SURFACE_MORE *pMore, DD_CREATESURFACEDATA *pData, HANDLE *phNew)
{
    Kernel.Number = 1;
    return NtGdiDdCreateSurface(hDirectDraw, phOld, pDesc, pGlobal, pLocal, pMore, pData, phNew);
}

HANDLE APIENTRY NtGdiDdCreateSurfaceObject(HANDLE hDirectDraw, HANDLE hSurface, PDD_SURFACE_LOCAL pLocal, PDD_SURFACE_MORE pMore,
                                           PDD_SURFACE_GLOBAL pGlobal, BOOL bComplete)
{
    Kernel.Calls++;
    Kernel.Handles[0] = hDirectDraw;
    Kernel.Handles[1] = hSurface;
    Kernel.Local[0] = *pLocal;
    Kernel.More[0] = *pMore;
    Kernel.Global[0] = *pGlobal;
    Kernel.Flag = bComplete;
    return UlongToHandle(0xE0000007);
}

#define SIMPLE(Type, Name, Parameters, ...) \
    Type APIENTRY Name Parameters { HANDLE Seen[] = { __VA_ARGS__ }; Kernel.Calls++; memcpy(Kernel.Handles, Seen, sizeof(Seen)); return (Type)(ULONG_PTR)Kernel.Result; }

SIMPLE(HANDLE, NtGdiDdCreateDirectDrawObject, (HDC hdc), hdc)
SIMPLE(BOOL, NtGdiDdDeleteDirectDrawObject, (HANDLE h), h)
SIMPLE(BOOL, NtGdiDdDeleteSurfaceObject, (HANDLE h), h)
SIMPLE(DWORD, NtGdiDdDestroySurface, (HANDLE h, BOOL b), h, (HANDLE)(ULONG_PTR)b)
SIMPLE(DWORD, NtGdiDdDestroyD3DBuffer, (HANDLE h), h)
SIMPLE(BOOL, NtGdiDdAttachSurface, (HANDLE a, HANDLE b), a, b)
SIMPLE(NTSTATUS, NtGdiDdUnattachSurface, (HANDLE a, HANDLE b), a, b)
SIMPLE(DWORD, NtGdiDdCreateSurfaceEx, (HANDLE a, HANDLE b, DWORD n), a, b, (HANDLE)(ULONG_PTR)n)
SIMPLE(BOOL, NtGdiDdReenableDirectDrawObject, (HANDLE h, BOOL *p), h, p)
SIMPLE(BOOL, NtGdiDdResetVisrgn, (HANDLE h, HWND w), h, w)
SIMPLE(HDC, NtGdiDdGetDC, (HANDLE h, PALETTEENTRY *p), h, p)
SIMPLE(BOOL, NtGdiDdReleaseDC, (HANDLE h), h)
SIMPLE(HANDLE, NtGdiDdGetDxHandle, (HANDLE a, HANDLE b, BOOL r), a, b, (HANDLE)(ULONG_PTR)r)
SIMPLE(BOOL, NtGdiDdSetGammaRamp, (HANDLE h, HDC d, LPVOID p), h, d, p)
SIMPLE(DWORD, NtGdiD3dContextDestroyAll, (LPD3DNTHAL_CONTEXTDESTROYALLDATA p), p)

static DWORD CanCreate(HANDLE hDirectDraw, PDD_CANCREATESURFACEDATA pData)
{
    Kernel.Calls++;
    Kernel.Handles[0] = hDirectDraw;
    Kernel.CanCreate = *pData;
    Kernel.Desc = *pData->lpDDSurfaceDesc;
    pData->ddRVal = Kernel.hr;
    return Kernel.Result;
}

DWORD APIENTRY NtGdiDdCanCreateSurface(HANDLE h, PDD_CANCREATESURFACEDATA p) { return CanCreate(h, p); }
DWORD APIENTRY NtGdiDdCanCreateD3DBuffer(HANDLE h, PDD_CANCREATESURFACEDATA p) { Kernel.Number = 1; return CanCreate(h, p); }

#define ONE(Name, Type, Field, ...) \
    DWORD APIENTRY Name(HANDLE h, Type *p) { Kernel.Calls++; Kernel.Handles[0] = h; Kernel.Field = *p; p->ddRVal = Kernel.hr; __VA_ARGS__; return Kernel.Result; }

ONE(NtGdiDdGetBltStatus, DD_GETBLTSTATUSDATA, Status)
ONE(NtGdiDdSetColorKey, DD_SETCOLORKEYDATA, Key)
ONE(NtGdiDdWaitForVerticalBlank, DD_WAITFORVERTICALBLANKDATA, Wait, p->bIsInVB = 77)
ONE(NtGdiDdGetAvailDriverMemory, DD_GETAVAILDRIVERMEMORYDATA, Memory, p->dwTotal = 0x800000, p->dwFree = 0x400000)
ONE(NtGdiDdSetExclusiveMode, DD_SETEXCLUSIVEMODEDATA, Exclusive)
ONE(NtGdiDdFlipToGDISurface, DD_FLIPTOGDISURFACEDATA, ToGdi)

DWORD APIENTRY NtGdiDdGetFlipStatus(HANDLE h, PDD_GETFLIPSTATUSDATA p)
{
    Kernel.Calls++;
    Kernel.Handles[0] = h;
    Kernel.Status.dwFlags = p->dwFlags;
    Kernel.In = p->ddRVal;
    p->ddRVal = Kernel.hr;
    return Kernel.Result;
}

DWORD APIENTRY NtGdiDdGetScanLine(HANDLE h, PDD_GETSCANLINEDATA p)
{
    Kernel.Calls++;
    Kernel.Handles[0] = h;
    Kernel.Line = p->dwScanLine;
    Kernel.In = p->ddRVal;
    p->dwScanLine = 345;
    p->ddRVal = Kernel.hr;
    return Kernel.Result;
}

DWORD APIENTRY NtGdiDdLock(HANDLE h, PDD_LOCKDATA p, HDC hdc)
{
    Kernel.Calls++;
    Kernel.Handles[0] = h;
    Kernel.Handles[1] = hdc;
    Kernel.Lock = *p;
    p->lpSurfData = (void *)0x7654000;
    p->ddRVal = Kernel.hr;
    return Kernel.Result;
}

DWORD APIENTRY NtGdiDdLockD3D(HANDLE h, PDD_LOCKDATA p) { Kernel.Number = 1; return NtGdiDdLock(h, p, NULL); }

DWORD APIENTRY NtGdiDdUnlock(HANDLE h, PDD_UNLOCKDATA p)
{
    Kernel.In = p->ddRVal;
    Kernel.Calls++;
    Kernel.Handles[0] = h;
    p->ddRVal = Kernel.hr;
    return Kernel.Result;
}

DWORD APIENTRY NtGdiDdUnlockD3D(HANDLE h, PDD_UNLOCKDATA p) { Kernel.Number = 1; return NtGdiDdUnlock(h, p); }

DWORD APIENTRY NtGdiDdBlt(HANDLE a, HANDLE b, PDD_BLTDATA p)
{
    Kernel.Calls++;
    Kernel.Handles[0] = a;
    Kernel.Handles[1] = b;
    Kernel.Blt = *p;
    p->ddRVal = Kernel.hr;
    return Kernel.Result;
}

DWORD APIENTRY NtGdiDdFlip(HANDLE a, HANDLE b, HANDLE c, HANDLE d, PDD_FLIPDATA p)
{
    HANDLE Seen[] = { a, b, c, d };

    Kernel.Calls++;
    memcpy(Kernel.Handles, Seen, sizeof(Seen));
    Kernel.Flip = *p;
    p->ddRVal = Kernel.hr;
    return Kernel.Result;
}

DWORD APIENTRY NtGdiDdAddAttachedSurface(HANDLE a, HANDLE b, PDD_ADDATTACHEDSURFACEDATA p)
{
    Kernel.In = p->ddRVal;
    Kernel.Calls++;
    Kernel.Handles[0] = a;
    Kernel.Handles[1] = b;
    p->ddRVal = Kernel.hr;
    return Kernel.Result;
}

DWORD APIENTRY NtGdiDdUpdateOverlay(HANDLE a, HANDLE b, PDD_UPDATEOVERLAYDATA p)
{
    Kernel.Calls++;
    Kernel.Handles[0] = a;
    Kernel.Handles[1] = b;
    Kernel.Overlay = *p;
    p->ddRVal = Kernel.hr;
    return Kernel.Result;
}

DWORD APIENTRY NtGdiDdSetOverlayPosition(HANDLE a, HANDLE b, PDD_SETOVERLAYPOSITIONDATA p)
{
    Kernel.Calls++;
    Kernel.Handles[0] = a;
    Kernel.Handles[1] = b;
    Kernel.Position = *p;
    p->ddRVal = Kernel.hr;
    return Kernel.Result;
}

DWORD APIENTRY NtGdiDdGetDriverInfo(HANDLE h, PDD_GETDRIVERINFODATA p)
{
    DWORD Payload[16] = { 0 }, cj = Kernel.Number;

    Kernel.Calls++;
    Kernel.Handles[0] = h;
    Kernel.Info = *p;
    Payload[0] = cj;
    Payload[1] = 0x1234;
    p->ddRVal = Kernel.hr;
    p->dwActualSize = cj;
    if (Kernel.hr == DD_OK)
        memcpy(p->lpvData, Payload, min(cj, p->dwExpectedSize));
    return Kernel.Result;
}

BOOL APIENTRY NtGdiDdQueryDirectDrawObject(HANDLE h, PDD_HALINFO pHal, DWORD *pFlags, LPD3DNTHAL_CALLBACKS pCallbacks,
                                           LPD3DNTHAL_GLOBALDRIVERDATA pGlobal, PDD_D3DBUFCALLBACKS pBuffers,
                                           LPDDSURFACEDESC pFormats, DWORD *pcHeaps, VIDEOMEMORY *pHeaps, DWORD *pcFourCC,
                                           DWORD *pFourCC)
{
    DWORD i;

    Kernel.Calls++;
    Kernel.Handles[0] = h;
    if (!Kernel.Result)
        return FALSE;
    memset(pHal, 0, sizeof(*pHal));
    pHal->dwSize = Kernel.HalSize;
    pHal->vmiData.fpPrimary = 0x1000;
    pHal->vmiData.dwDisplayWidth = 1024;
    pHal->vmiData.lDisplayPitch = -4096;
    pHal->vmiData.ddpfDisplay.dwRGBBitCount = 32;
    pHal->vmiData.dwAlphaAlign = 16;
    pHal->ddCaps.dwSize = sizeof(pHal->ddCaps);
    pHal->ddCaps.ddsCaps.dwCaps = 0x7777;
    pHal->dwFlags = DDHALINFO_GETDRIVERINFOSET;
    pFlags[0] = 1;
    pFlags[1] = 2;
    pFlags[2] = 3;
    *pcHeaps = Kernel.Heaps;
    *pcFourCC = Kernel.FourCCs;
    if (pCallbacks)
    {
        memset(pCallbacks, 0, sizeof(*pCallbacks));
        pCallbacks->dwSize = sizeof(*pCallbacks);
    }
    if (pGlobal)
    {
        memset(pGlobal, 0, sizeof(*pGlobal));
        pGlobal->dwSize = sizeof(*pGlobal);
        pGlobal->hwCaps.dwMaxVertexCount = 0xFFFF;
        pGlobal->dwNumClipVertices = 5;
        pGlobal->dwNumTextureFormats = Kernel.Formats;
    }
    if (pBuffers)
    {
        memset(pBuffers, 0, sizeof(*pBuffers));
        pBuffers->dwSize = sizeof(*pBuffers);
        pBuffers->dwFlags = 0x1F;
    }
    for (i = 0; pFormats && i < Kernel.Formats; i++)
    {
        memset(&pFormats[i], 0, sizeof(pFormats[i]));
        pFormats[i].dwSize = sizeof(pFormats[i]);
        pFormats[i].dwFlags = DDSD_PIXELFORMAT;
        pFormats[i].ddpfPixelFormat.dwRGBBitCount = 16 + i;
        pFormats[i].ddsCaps.dwCaps = DDSCAPS_TEXTURE;
    }
    for (i = 0; pHeaps && i < Kernel.Heaps; i++)
    {
        memset(&pHeaps[i], 0, sizeof(pHeaps[i]));
        pHeaps[i].dwFlags = VIDMEM_ISLINEAR;
        pHeaps[i].fpStart = 0x10000 * (i + 1);
        pHeaps[i].fpEnd = 0x10000 * (i + 2) - 1;
        pHeaps[i].ddsCaps.dwCaps = 0x100 + i;
        pHeaps[i].ddsCapsAlt.dwCaps = 0x200 + i;
    }
    for (i = 0; pFourCC && i < Kernel.FourCCs; i++)
        pFourCC[i] = 0xABC0 + i;
    if (Kernel.Pattern)
    {
        Fill(&pHal->vmiData, sizeof(pHal->vmiData));
        Fill(&pHal->ddCaps, sizeof(pHal->ddCaps));
        Kernel.Hal = *pHal;
        if (pGlobal)
        {
            Fill(&pGlobal->hwCaps, sizeof(pGlobal->hwCaps));
            pGlobal->dwNumVertices = 0x1234;
            Kernel.Driver = *pGlobal;
        }
        if (pFormats)
        {
            Fill(pFormats, sizeof(*pFormats));
            Kernel.Format = *pFormats;
        }
        if (pHeaps)
        {
            Fill(pHeaps, sizeof(*pHeaps));
            Kernel.Heap = *pHeaps;
        }
    }
    Kernel.Pointers[0] = pFormats;
    Kernel.Pointers[1] = pHeaps;
    return TRUE;
}

BOOL APIENTRY NtGdiD3dContextCreate(HANDLE a, HANDLE b, HANDLE c, D3DNTHAL_CONTEXTCREATEI *p)
{
    Kernel.Calls++;
    Kernel.Handles[0] = a;
    Kernel.Handles[1] = b;
    Kernel.Handles[2] = c;
    Kernel.Context = *p;
    p->ddrval = Kernel.hr;
    if (Kernel.hr == DD_OK)
        p->dwhContext = HIGH_HANDLE;
    return Kernel.Result;
}

DWORD APIENTRY NtGdiD3dContextDestroy(LPD3DNTHAL_CONTEXTDESTROYDATA p)
{
    Kernel.Calls++;
    Kernel.Destroy = *p;
    p->ddrval = Kernel.hr;
    return Kernel.Result;
}

DWORD APIENTRY NtGdiD3dValidateTextureStageState(LPD3DNTHAL_VALIDATETEXTURESTAGESTATEDATA p)
{
    Kernel.Calls++;
    Kernel.Destroy.dwhContext = p->dwhContext;
    Kernel.Validate = *p;
    p->dwNumPasses = 2;
    p->ddrval = Kernel.hr;
    return Kernel.Result;
}

DWORD APIENTRY NtGdiD3dDrawPrimitives2(HANDLE a, HANDLE b, LPD3DNTHAL_DRAWPRIMITIVES2DATA p, FLATPTR *pfpCmd, DWORD *pcjCmd,
                                       FLATPTR *pfpVtx, DWORD *pcjVtx)
{
    Kernel.Calls++;
    Kernel.Handles[0] = a;
    Kernel.Handles[1] = b;
    Kernel.Draw = *p;
    Kernel.Pointers[0] = pfpCmd;
    Kernel.Pointers[1] = pfpVtx;
    if (Kernel.Swaps)
    {
        *pfpCmd = 0x4440000;
        *pfpVtx = 0x5550000;
        *pcjVtx = 0x8000;
    }
    p->ddrval = Kernel.hr;
    p->dwErrorOffset = 0x99;
    return Kernel.Result;
}

#include "wow64_ddraw_code.h"

static void *User(SIZE_T Size)
{
    BYTE *p = Arena + ArenaUsed;

    ArenaUsed += (Size + 23) & ~(SIZE_T)7;
    if (ArenaUsed > ARENA_SIZE)
        abort();
    memset(p, 0, Size);
    memset(p + Size, 0xCC, 8);
    return p;
}

static BOOL Intact(const void *p, SIZE_T Size)
{
    static const BYTE Guard[8] = { 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC };

    return !memcmp((const BYTE *)p + Size, Guard, sizeof(Guard));
}

static void Begin(void)
{
    ArenaUsed = 0;
    AllocationFails = FALSE;
    TempAsked = 0;
    memset(&Kernel, 0, sizeof(Kernel));
    Kernel.Result = DDHAL_DRIVER_HANDLED;
    Kernel.HalSize = sizeof(DD_HALINFO);
    memset(Args, 0, sizeof(Args));
}

static UINT Low(const void *p)
{
    return PtrToUlong(p);
}

#define NEW(Type) ((Type *)User(sizeof(Type)))
#define OBJECT ULongToPtr(0x100)

static void CheckCreate(BOOL Buffer)
{
    const DWORD Count = Buffer ? 1 : 3;
    ULONG *Old = User(Count * sizeof(ULONG)), *New = User(Count * sizeof(ULONG));
    DDSURFACEDESC32 *Desc = NEW(DDSURFACEDESC32);
    DD_SURFACE_GLOBAL32 *Global = User(Count * sizeof(*Global));
    DD_SURFACE_LOCAL32 *Local = User(Count * sizeof(*Local));
    DD_SURFACE_MORE32 *More = User(Count * sizeof(*More));
    DD_CREATESURFACEDATA32 *Data = NEW(DD_CREATESURFACEDATA32);
    UINT Arguments[] = { 0x100, Low(Old), Low(Desc), Low(Global), Low(Local), Low(More), Low(Data), Low(New) };
    DWORD i;

    Desc->dwSize = sizeof(*Desc);
    Desc->dwFlags = 0x1007;
    Desc->dwHeight = 480;
    Desc->dwAlphaBitDepth = 8;
    Desc->lpSurface = 0x90000000;
    Desc->ddckCKSrcBlt.dwColorSpaceHighValue = 0xF00;
    Desc->ddpfPixelFormat.dwRGBBitCount = 24;
    Desc->ddsCaps.dwCaps = 0x840;
    for (i = 0; i < Count; i++)
    {
        Old[i] = 0x200 + i;
        Global[i].wWidth = 640 >> i;
        Global[i].wHeight = 480 >> i;
        Global[i].lPitch = 2560;
        Global[i].ddpfSurface.dwFourCC = 0x31545844;
        Local[i].dwFlags = 0x2000 + i;
        Local[i].ddsCaps.dwCaps = 0x40 + i;
        Local[i].ddckCKSrcBlt.dwColorSpaceLowValue = 0xF0 + i;
        Local[i].ddckCKDestBlt.dwColorSpaceHighValue = 0xE0 + i;
        More[i].dwMipMapCount = 3 - i;
        More[i].ddsCapsEx.dwCaps2 = 0x30 + i;
        More[i].dwSurfaceHandle = 10 + i;
    }
    Data->dwSCnt = Count;
    memcpy(Args, Arguments, sizeof(Arguments));

    HOST_CHECK((Buffer ? wow64_NtGdiDdCreateD3DBuffer(Args) : wow64_NtGdiDdCreateSurface(Args)) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Calls == 1 && Kernel.Number == Buffer && Kernel.Handles[0] == OBJECT && Kernel.Create.dwSCnt == Count);
    HOST_CHECK(Kernel.Desc.dwSize == sizeof(DDSURFACEDESC) && Kernel.Desc.dwFlags == 0x1007 && Kernel.Desc.dwHeight == 480);
    HOST_CHECK(Kernel.Desc.dwAlphaBitDepth == 8 && Kernel.Desc.lpSurface == ULongToPtr(0x90000000));
    HOST_CHECK(Kernel.Desc.ddckCKSrcBlt.dwColorSpaceHighValue == 0xF00 && Kernel.Desc.ddpfPixelFormat.dwRGBBitCount == 24);
    HOST_CHECK(Kernel.Desc.ddsCaps.dwCaps == 0x840);
    for (i = 0; i < Count; i++)
    {
        HOST_CHECK(Kernel.Old[i] == ULongToPtr(0x200 + i));
        HOST_CHECK(Kernel.Global[i].wWidth == 640u >> i && Kernel.Global[i].wHeight == 480u >> i && Kernel.Global[i].lPitch == 2560);
        HOST_CHECK(Kernel.Global[i].ddpfSurface.dwFourCC == 0x31545844);
        HOST_CHECK(Kernel.Local[i].dwFlags == 0x2000 + i && Kernel.Local[i].ddsCaps.dwCaps == 0x40 + i);
        HOST_CHECK(Kernel.Local[i].ddckCKSrcBlt.dwColorSpaceLowValue == 0xF0 + i);
        HOST_CHECK(Kernel.Local[i].ddckCKDestBlt.dwColorSpaceHighValue == 0xE0 + i);
        HOST_CHECK(Kernel.More[i].dwMipMapCount == 3 - i && Kernel.More[i].ddsCapsEx.dwCaps2 == 0x30 + i);
        HOST_CHECK(Kernel.More[i].dwSurfaceHandle == 10 + i);
        HOST_CHECK(Global[i].fpVidMem == 0x123000 + i && Global[i].lPitch == -1024 - (LONG)i && Global[i].dwUserMemSize == 0x9000 + i);
        HOST_CHECK(Global[i].fpHeapOffset == 0x4560 + i && Global[i].wWidth == 640u >> i);
        HOST_CHECK(Global[i].ddpfSurface.dwFourCC == 0x31545844);
        HOST_CHECK(Local[i].ddsCaps.dwCaps == 0x5000 + i && Local[i].dwFlags == 0x2000 + i);
        HOST_CHECK(More[i].ddsCapsEx.dwCaps4 == 0x6000 + i && More[i].dwSurfaceHandle == 10 + i);
        HOST_CHECK(New[i] == 0xE0000000 + i && Old[i] == 0x200 + i);
    }
    HOST_CHECK(Data->ddRVal == DD_OK && Data->dwSCnt == Count);
    HOST_CHECK(Intact(New, Count * sizeof(ULONG)) && Intact(Global, Count * sizeof(*Global)) && Intact(Local, Count * sizeof(*Local)));
    HOST_CHECK(Intact(More, Count * sizeof(*More)) && Intact(Data, sizeof(*Data)));

    New[0] = 0xDEAD;
    Global[0].fpVidMem = 0xBEEF;
    Kernel.hr = DDERR_OUTOFVIDEOMEMORY;
    HOST_CHECK((Buffer ? wow64_NtGdiDdCreateD3DBuffer(Args) : wow64_NtGdiDdCreateSurface(Args)) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Data->ddRVal == DDERR_OUTOFVIDEOMEMORY && New[0] == 0xDEAD && Global[0].fpVidMem == 0xBEEF);

    Kernel.Calls = 0;
    AllocationFails = TRUE;
    HOST_CHECK((Buffer ? wow64_NtGdiDdCreateD3DBuffer(Args) : wow64_NtGdiDdCreateSurface(Args)) == DDHAL_DRIVER_NOTHANDLED);
    HOST_CHECK(Kernel.Calls == 0 && New[0] == 0xDEAD);
    AllocationFails = FALSE;
    Data->dwSCnt = 0;
    HOST_CHECK((Buffer ? wow64_NtGdiDdCreateD3DBuffer(Args) : wow64_NtGdiDdCreateSurface(Args)) == DDHAL_DRIVER_NOTHANDLED);
}

static void TestCreate(void)
{
    Begin();
    CheckCreate(FALSE);
    Begin();
    CheckCreate(TRUE);
}

static void TestSurfaceObject(void)
{
    DD_SURFACE_GLOBAL32 *Global;
    DD_SURFACE_LOCAL32 *Local;
    DD_SURFACE_MORE32 *More;

    Begin();
    Global = NEW(DD_SURFACE_GLOBAL32);
    Local = NEW(DD_SURFACE_LOCAL32);
    More = NEW(DD_SURFACE_MORE32);
    Global->fpVidMem = 0x81230000;
    Local->rcOverlaySrc.bottom = 12;
    More->dwSurfaceHandle = 9;
    Args[0] = 0x100; Args[1] = 0x200; Args[2] = Low(Local); Args[3] = Low(More); Args[4] = Low(Global); Args[5] = TRUE;
    HOST_CHECK((UINT)wow64_NtGdiDdCreateSurfaceObject(Args) == 0xE0000007);
    HOST_CHECK(Kernel.Handles[0] == OBJECT && Kernel.Handles[1] == ULongToPtr(0x200) && Kernel.Flag);
    HOST_CHECK(Kernel.Global[0].fpVidMem == 0x81230000 && Kernel.Local[0].rcOverlaySrc.bottom == 12);
    HOST_CHECK(Kernel.More[0].dwSurfaceHandle == 9);
}

static void TestCanCreate(void)
{
    DD_CANCREATESURFACEDATA32 *Data;
    DDSURFACEDESC32 *Desc;
    BOOL Buffer;

    for (Buffer = FALSE; Buffer <= TRUE; Buffer++)
    {
        Begin();
        Data = NEW(DD_CANCREATESURFACEDATA32);
        Desc = NEW(DDSURFACEDESC32);
        Desc->dwWidth = 77;
        Desc->ddsCaps.dwCaps = 0x44;
        Data->lpDDSurfaceDesc = Low(Desc);
        Data->bIsDifferentPixelFormat = 1;
        Kernel.hr = DDERR_INVALIDCAPS;
        Args[0] = 0x100; Args[1] = Low(Data);
        HOST_CHECK((Buffer ? wow64_NtGdiDdCanCreateD3DBuffer(Args) : wow64_NtGdiDdCanCreateSurface(Args)) == DDHAL_DRIVER_HANDLED);
        HOST_CHECK(Kernel.Calls == 1 && Kernel.Number == Buffer && Kernel.Handles[0] == OBJECT);
        HOST_CHECK(Kernel.Desc.dwWidth == 77 && Kernel.Desc.ddsCaps.dwCaps == 0x44 && Kernel.CanCreate.bIsDifferentPixelFormat == 1);
        HOST_CHECK(Data->ddRVal == DDERR_INVALIDCAPS && Data->lpDDSurfaceDesc == Low(Desc) && Intact(Data, sizeof(*Data)));
    }
}

static void TestLock(void)
{
    DD_LOCKDATA32 *Data;
    DD_UNLOCKDATA32 *Unlock;
    BOOL Buffer;

    for (Buffer = FALSE; Buffer <= TRUE; Buffer++)
    {
        Begin();
        Data = NEW(DD_LOCKDATA32);
        Data->bHasRect = TRUE;
        Data->rArea.left = 1; Data->rArea.top = 2; Data->rArea.right = 3; Data->rArea.bottom = 4;
        Data->dwFlags = DDLOCK_READONLY;
        Args[0] = 0x200; Args[1] = Low(Data); Args[2] = 0x300;
        HOST_CHECK((Buffer ? wow64_NtGdiDdLockD3D(Args) : wow64_NtGdiDdLock(Args)) == DDHAL_DRIVER_HANDLED);
        HOST_CHECK(Kernel.Number == Buffer && Kernel.Handles[0] == ULongToPtr(0x200));
        HOST_CHECK(Kernel.Handles[1] == (Buffer ? NULL : ULongToPtr(0x300)));
        HOST_CHECK(Kernel.Lock.bHasRect && Kernel.Lock.rArea.left == 1 && Kernel.Lock.rArea.bottom == 4);
        HOST_CHECK(Kernel.Lock.dwFlags == DDLOCK_READONLY);
        HOST_CHECK(Data->lpSurfData == 0x7654000 && Data->ddRVal == DD_OK && Data->dwFlags == DDLOCK_READONLY);
        HOST_CHECK(Intact(Data, sizeof(*Data)));

        Unlock = NEW(DD_UNLOCKDATA32);
        Kernel.hr = DDERR_NOTLOCKED;
        Args[1] = Low(Unlock);
        HOST_CHECK((Buffer ? wow64_NtGdiDdUnlockD3D(Args) : wow64_NtGdiDdUnlock(Args)) == DDHAL_DRIVER_HANDLED);
        HOST_CHECK(Kernel.Calls == 2 && Unlock->ddRVal == DDERR_NOTLOCKED && Intact(Unlock, sizeof(*Unlock)));
    }
}

static void TestBlt(void)
{
    DD_BLTDATA32 *Data;

    Begin();
    Data = NEW(DD_BLTDATA32);
    Data->rDest.right = 10; Data->rSrc.bottom = 20;
    Data->dwFlags = DDBLT_COLORFILL; Data->dwROPFlags = 5;
    Data->bltFX.dwSize = sizeof(Data->bltFX);
    Data->bltFX.dwDDFX = 0x11; Data->bltFX.dwROP = 0xCC0020; Data->bltFX.dwZDestConstBitDepth = 24;
    Data->bltFX.dwZDestConst = 1; Data->bltFX.dwZSrcConstBitDepth = 2; Data->bltFX.dwZSrcConst = 3;
    Data->bltFX.dwAlphaEdgeBlendBitDepth = 4; Data->bltFX.dwAlphaEdgeBlend = 5; Data->bltFX.dwReserved = 6;
    Data->bltFX.dwAlphaDestConstBitDepth = 7; Data->bltFX.dwAlphaDestConst = 8; Data->bltFX.dwAlphaSrcConstBitDepth = 9;
    Data->bltFX.dwAlphaSrcConst = 10; Data->bltFX.dwFillColor = 0xFF123456;
    Data->bltFX.ddckDestColorkey.dwColorSpaceLowValue = 11; Data->bltFX.ddckSrcColorkey.dwColorSpaceHighValue = 12;
    Data->IsClipped = TRUE; Data->rOrigDest.left = 13; Data->rOrigSrc.top = 14;
    Data->dwRectCnt = 2; Data->prDestRects = 0x80001000;
    Data->dwAFlags = DDBLT_AFLAGS; Data->ddargbScaleFactors.alpha = 0x80;
    Kernel.hr = DDERR_WASSTILLDRAWING;
    Args[0] = 0x200; Args[1] = 0x201; Args[2] = Low(Data);
    HOST_CHECK(wow64_NtGdiDdBlt(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Handles[0] == ULongToPtr(0x200) && Kernel.Handles[1] == ULongToPtr(0x201));
    HOST_CHECK(Kernel.Blt.rDest.right == 10 && Kernel.Blt.rSrc.bottom == 20);
    HOST_CHECK(Kernel.Blt.dwFlags == DDBLT_COLORFILL && Kernel.Blt.dwROPFlags == 5);
    HOST_CHECK(Kernel.Blt.bltFX.dwSize == sizeof(DDBLTFX) && Kernel.Blt.bltFX.dwDDFX == 0x11 && Kernel.Blt.bltFX.dwROP == 0xCC0020);
    HOST_CHECK(Kernel.Blt.bltFX.dwZDestConstBitDepth == 24 && Kernel.Blt.bltFX.dwZDestConst == 1);
    HOST_CHECK(Kernel.Blt.bltFX.dwZSrcConstBitDepth == 2 && Kernel.Blt.bltFX.dwZSrcConst == 3);
    HOST_CHECK(Kernel.Blt.bltFX.dwAlphaEdgeBlendBitDepth == 4 && Kernel.Blt.bltFX.dwAlphaEdgeBlend == 5);
    HOST_CHECK(Kernel.Blt.bltFX.dwAlphaDestConstBitDepth == 7 && Kernel.Blt.bltFX.dwAlphaDestConst == 8);
    HOST_CHECK(Kernel.Blt.bltFX.dwAlphaSrcConstBitDepth == 9 && Kernel.Blt.bltFX.dwAlphaSrcConst == 10);
    HOST_CHECK(Kernel.Blt.bltFX.dwFillColor == 0xFF123456 && Kernel.Blt.bltFX.ddckDestColorkey.dwColorSpaceLowValue == 11);
    HOST_CHECK(Kernel.Blt.bltFX.ddckSrcColorkey.dwColorSpaceHighValue == 12);
    HOST_CHECK(Kernel.Blt.IsClipped && Kernel.Blt.rOrigDest.left == 13 && Kernel.Blt.rOrigSrc.top == 14);
    HOST_CHECK(Kernel.Blt.dwRectCnt == 2 && Kernel.Blt.prDestRects == ULongToPtr(0x80001000));
    HOST_CHECK(Kernel.Blt.dwAFlags == DDBLT_AFLAGS && Kernel.Blt.ddargbScaleFactors.alpha == 0x80);
    HOST_CHECK(Data->ddRVal == DDERR_WASSTILLDRAWING && Data->IsClipped && Data->bltFX.dwSize == sizeof(Data->bltFX));
    HOST_CHECK(Intact(Data, sizeof(*Data)));
}

static void TestOverlay(void)
{
    DD_UPDATEOVERLAYDATA32 *Data;
    DD_SETOVERLAYPOSITIONDATA32 *Position;

    Begin();
    Data = NEW(DD_UPDATEOVERLAYDATA32);
    Data->rDest.left = 1; Data->rSrc.right = 2; Data->dwFlags = DDOVER_SHOW;
    Data->overlayFX.dwAlphaEdgeBlendBitDepth = 3; Data->overlayFX.dwAlphaDestConstBitDepth = 4;
    Data->overlayFX.dwAlphaDestConst = 5; Data->overlayFX.dwAlphaSrcConstBitDepth = 6; Data->overlayFX.dwAlphaSrcConst = 7;
    Data->overlayFX.dckDestColorkey.dwColorSpaceLowValue = 8; Data->overlayFX.dckSrcColorkey.dwColorSpaceHighValue = 9;
    Data->overlayFX.dwDDFX = 10; Data->overlayFX.dwFlags = 11;
    Args[0] = 0x200; Args[1] = 0x201; Args[2] = Low(Data);
    Kernel.hr = DDERR_INVALIDRECT;
    HOST_CHECK(wow64_NtGdiDdUpdateOverlay(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Handles[0] == ULongToPtr(0x200) && Kernel.Handles[1] == ULongToPtr(0x201));
    HOST_CHECK(Kernel.Overlay.rDest.left == 1 && Kernel.Overlay.rSrc.right == 2 && Kernel.Overlay.dwFlags == DDOVER_SHOW);
    HOST_CHECK(Kernel.Overlay.overlayFX.dwSize == sizeof(DDOVERLAYFX) && Kernel.Overlay.overlayFX.dwAlphaEdgeBlendBitDepth == 3);
    HOST_CHECK(Kernel.Overlay.overlayFX.dwAlphaDestConstBitDepth == 4 && Kernel.Overlay.overlayFX.dwAlphaDestConst == 5);
    HOST_CHECK(Kernel.Overlay.overlayFX.dwAlphaSrcConstBitDepth == 6 && Kernel.Overlay.overlayFX.dwAlphaSrcConst == 7);
    HOST_CHECK(Kernel.Overlay.overlayFX.dckDestColorkey.dwColorSpaceLowValue == 8);
    HOST_CHECK(Kernel.Overlay.overlayFX.dckSrcColorkey.dwColorSpaceHighValue == 9);
    HOST_CHECK(Kernel.Overlay.overlayFX.dwDDFX == 10 && Kernel.Overlay.overlayFX.dwFlags == 11);
    HOST_CHECK(Data->ddRVal == DDERR_INVALIDRECT && Intact(Data, sizeof(*Data)));

    Position = NEW(DD_SETOVERLAYPOSITIONDATA32);
    Position->lXPos = -5;
    Position->lYPos = 6;
    Args[2] = Low(Position);
    HOST_CHECK(wow64_NtGdiDdSetOverlayPosition(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Position.lXPos == -5 && Kernel.Position.lYPos == 6);
    HOST_CHECK(Position->ddRVal == DDERR_INVALIDRECT && Intact(Position, sizeof(*Position)));
}

static void TestStatus(void)
{
    DD_FLIPDATA32 *Flip;
    DD_ADDATTACHEDSURFACEDATA32 *Attach;
    DD_SETCOLORKEYDATA32 *Key;
    DD_GETBLTSTATUSDATA32 *Status;
    DD_GETFLIPSTATUSDATA32 *FlipStatus;
    DD_WAITFORVERTICALBLANKDATA32 *Wait;
    DD_GETSCANLINEDATA32 *Line;
    DD_GETAVAILDRIVERMEMORYDATA32 *Memory;
    DD_SETEXCLUSIVEMODEDATA32 *Exclusive;
    DD_FLIPTOGDISURFACEDATA32 *ToGdi;

    Begin();
    Kernel.hr = DDERR_SURFACELOST;
    Flip = NEW(DD_FLIPDATA32);
    Flip->dwFlags = DDFLIP_NOVSYNC;
    Args[0] = 0x200; Args[1] = 0x201; Args[2] = 0x202; Args[3] = 0x203; Args[4] = Low(Flip);
    HOST_CHECK(wow64_NtGdiDdFlip(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Handles[0] == ULongToPtr(0x200) && Kernel.Handles[1] == ULongToPtr(0x201));
    HOST_CHECK(Kernel.Handles[2] == ULongToPtr(0x202) && Kernel.Handles[3] == ULongToPtr(0x203));
    HOST_CHECK(Kernel.Flip.dwFlags == DDFLIP_NOVSYNC && Flip->ddRVal == DDERR_SURFACELOST && Intact(Flip, sizeof(*Flip)));

    Attach = NEW(DD_ADDATTACHEDSURFACEDATA32);
    Args[2] = Low(Attach);
    HOST_CHECK(wow64_NtGdiDdAddAttachedSurface(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Handles[1] == ULongToPtr(0x201) && Attach->ddRVal == DDERR_SURFACELOST && Intact(Attach, sizeof(*Attach)));

    Key = NEW(DD_SETCOLORKEYDATA32);
    Key->dwFlags = DDCKEY_SRCBLT;
    Key->ckNew.dwColorSpaceLowValue = 3;
    Key->ckNew.dwColorSpaceHighValue = 4;
    Args[1] = Low(Key);
    HOST_CHECK(wow64_NtGdiDdSetColorKey(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Key.dwFlags == DDCKEY_SRCBLT && Kernel.Key.ckNew.dwColorSpaceLowValue == 3);
    HOST_CHECK(Kernel.Key.ckNew.dwColorSpaceHighValue == 4 && Key->ddRVal == DDERR_SURFACELOST && Intact(Key, sizeof(*Key)));

    Status = NEW(DD_GETBLTSTATUSDATA32);
    Status->dwFlags = DDGBS_ISBLTDONE;
    Args[1] = Low(Status);
    HOST_CHECK(wow64_NtGdiDdGetBltStatus(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Status.dwFlags == DDGBS_ISBLTDONE && Status->ddRVal == DDERR_SURFACELOST && Intact(Status, sizeof(*Status)));

    FlipStatus = NEW(DD_GETFLIPSTATUSDATA32);
    FlipStatus->dwFlags = DDGFS_CANFLIP;
    Args[1] = Low(FlipStatus);
    HOST_CHECK(wow64_NtGdiDdGetFlipStatus(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Status.dwFlags == DDGFS_CANFLIP && FlipStatus->ddRVal == DDERR_SURFACELOST);
    HOST_CHECK(Intact(FlipStatus, sizeof(*FlipStatus)));

    Wait = NEW(DD_WAITFORVERTICALBLANKDATA32);
    Wait->dwFlags = DDWAITVB_I_TESTVB;
    Args[1] = Low(Wait);
    HOST_CHECK(wow64_NtGdiDdWaitForVerticalBlank(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Wait.dwFlags == DDWAITVB_I_TESTVB && Wait->bIsInVB == 77 && Wait->ddRVal == DDERR_SURFACELOST);
    HOST_CHECK(Intact(Wait, sizeof(*Wait)));

    Line = NEW(DD_GETSCANLINEDATA32);
    Args[1] = Low(Line);
    HOST_CHECK(wow64_NtGdiDdGetScanLine(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Line->dwScanLine == 345 && Line->ddRVal == DDERR_SURFACELOST && Intact(Line, sizeof(*Line)));

    Memory = NEW(DD_GETAVAILDRIVERMEMORYDATA32);
    Memory->DDSCaps.dwCaps = DDSCAPS_LOCALVIDMEM;
    Args[1] = Low(Memory);
    HOST_CHECK(wow64_NtGdiDdGetAvailDriverMemory(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Memory.DDSCaps.dwCaps == DDSCAPS_LOCALVIDMEM && Memory->dwTotal == 0x800000 && Memory->dwFree == 0x400000);
    HOST_CHECK(Memory->ddRVal == DDERR_SURFACELOST && Intact(Memory, sizeof(*Memory)));

    Exclusive = NEW(DD_SETEXCLUSIVEMODEDATA32);
    Exclusive->dwEnterExcl = TRUE;
    Args[1] = Low(Exclusive);
    HOST_CHECK(wow64_NtGdiDdSetExclusiveMode(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Exclusive.dwEnterExcl && Exclusive->ddRVal == DDERR_SURFACELOST && Intact(Exclusive, sizeof(*Exclusive)));

    ToGdi = NEW(DD_FLIPTOGDISURFACEDATA32);
    ToGdi->dwToGDI = TRUE;
    Args[1] = Low(ToGdi);
    Kernel.Result = DDHAL_DRIVER_NOTHANDLED;
    HOST_CHECK(wow64_NtGdiDdFlipToGDISurface(Args) == DDHAL_DRIVER_NOTHANDLED);
    HOST_CHECK(Kernel.ToGdi.dwToGDI && ToGdi->ddRVal == DDERR_SURFACELOST && Intact(ToGdi, sizeof(*ToGdi)));
    HOST_CHECK(Kernel.Calls == 10);
}

static void CheckInfo(const GUID *Guid, DWORD Native, DWORD Expected, DWORD Actual)
{
    DD_GETDRIVERINFODATA32 *Data;
    DWORD *Payload;

    Begin();
    Data = NEW(DD_GETDRIVERINFODATA32);
    Payload = User(Expected);
    Data->dwSize = sizeof(*Data);
    Data->dwFlags = 1;
    Data->guidInfo = *Guid;
    Data->dwExpectedSize = Expected;
    Data->lpvData = Low(Payload);
    Kernel.Number = Native;
    Args[0] = 0x100; Args[1] = Low(Data);
    HOST_CHECK(wow64_NtGdiDdGetDriverInfo(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Handles[0] == OBJECT && Kernel.Info.dwSize == sizeof(DD_GETDRIVERINFODATA) && Kernel.Info.dwFlags == 1);
    HOST_CHECK(IsEqualGUID(&Kernel.Info.guidInfo, Guid) && Kernel.Info.dwExpectedSize == Expected);
    HOST_CHECK(Kernel.Info.lpvData == Payload);
    HOST_CHECK(Data->dwActualSize == Actual && Data->ddRVal == DD_OK);
    HOST_CHECK((Expected < 4 || Payload[0] == Actual) && (Expected < 8 || Payload[1] == 0x1234));
    HOST_CHECK(Intact(Payload, Expected) && Intact(Data, sizeof(*Data)));

    Kernel.hr = DDERR_CURRENTLYNOTAVAIL;
    memset(Payload, 0x55, Expected);
    HOST_CHECK(wow64_NtGdiDdGetDriverInfo(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Data->ddRVal == DDERR_CURRENTLYNOTAVAIL && (Expected < 4 || Payload[0] == 0x55555555));
}

static void TestInfo(void)
{
    static const GUID Caps = { 0x7de41f80, 0x9d93, 0x11d0, { 0x89, 0xab, 0x00, 0xa0, 0xc9, 0x05, 0x41, 0x29 } };

    CheckInfo(&Caps, 60, 60, 60);
    CheckInfo(&GUID_MiscellaneousCallbacks, sizeof(DD_MISCELLANEOUSCALLBACKS), 12, 12);
    CheckInfo(&GUID_NTCallbacks, sizeof(DD_NTCALLBACKS), 20, 20);
    CheckInfo(&GUID_Miscellaneous2Callbacks, sizeof(DD_MISCELLANEOUS2CALLBACKS), 24, 24);
    CheckInfo(&GUID_D3DCallbacks3, sizeof(D3DNTHAL_CALLBACKS3), 24, 24);
    CheckInfo(&GUID_D3DCallbacks3, sizeof(D3DNTHAL_CALLBACKS3), 0, 24);
}

static void TestQuery(void)
{
    DD_HALINFO32 *Hal;
    D3DNTHAL_CALLBACKS32 *Callbacks;
    D3DNTHAL_GLOBALDRIVERDATA32 *Global;
    DD_D3DBUFCALLBACKS32 *Buffers;
    DDSURFACEDESC32 *Formats;
    VIDEOMEMORY32 *Heaps;
    DWORD *Flags, *HeapCount, *FourCCCount, *FourCC, i;

    Begin();
    Kernel.Heaps = 3;
    Kernel.Formats = 5;
    Kernel.FourCCs = 2;
    Hal = NEW(DD_HALINFO32);
    Callbacks = NEW(D3DNTHAL_CALLBACKS32);
    Global = NEW(D3DNTHAL_GLOBALDRIVERDATA32);
    Buffers = NEW(DD_D3DBUFCALLBACKS32);
    Formats = User(5 * sizeof(*Formats));
    Heaps = User(3 * sizeof(*Heaps));
    Flags = User(12);
    HeapCount = User(4);
    FourCCCount = User(4);
    FourCC = User(8);
    memset(Callbacks, 0xEE, sizeof(*Callbacks));
    Args[0] = 0x100; Args[1] = Low(Hal); Args[2] = Low(Flags); Args[7] = Low(HeapCount); Args[9] = Low(FourCCCount);
    HOST_CHECK(wow64_NtGdiDdQueryDirectDrawObject(Args) == TRUE);
    HOST_CHECK(Kernel.Calls == 1 && Kernel.Handles[0] == OBJECT);
    HOST_CHECK(Hal->dwSize == sizeof(*Hal) && Hal->vmiData.fpPrimary == 0x1000 && Hal->vmiData.dwDisplayWidth == 1024);
    HOST_CHECK(Hal->vmiData.lDisplayPitch == -4096 && Hal->vmiData.ddpfDisplay.dwRGBBitCount == 32 && Hal->vmiData.dwAlphaAlign == 16);
    HOST_CHECK(Hal->ddCaps.dwSize == sizeof(DDNTCORECAPS) && Hal->ddCaps.ddsCaps.dwCaps == 0x7777);
    HOST_CHECK(Hal->dwFlags == DDHALINFO_GETDRIVERINFOSET && !Hal->GetDriverInfo && !Hal->lpD3DHALCallbacks);
    HOST_CHECK(Flags[0] == 1 && Flags[1] == 2 && Flags[2] == 3 && *HeapCount == 3 && *FourCCCount == 2);
    HOST_CHECK(Intact(Hal, sizeof(*Hal)) && Intact(Flags, 12) && Callbacks->dwSize == 0xEEEEEEEE);

    Args[3] = Low(Callbacks); Args[4] = Low(Global); Args[5] = Low(Buffers); Args[6] = Low(Formats); Args[8] = Low(Heaps);
    Args[10] = Low(FourCC);
    Kernel.HalSize = sizeof(DD_HALINFO_V4);
    HOST_CHECK(wow64_NtGdiDdQueryDirectDrawObject(Args) == TRUE);
    HOST_CHECK(Hal->dwSize == 404);
    HOST_CHECK(Callbacks->dwSize == sizeof(*Callbacks) && !Callbacks->Callbacks[0] && !Callbacks->Callbacks[33]);
    HOST_CHECK(Global->dwSize == sizeof(*Global) && Global->hwCaps.dwMaxVertexCount == 0xFFFF && Global->dwNumClipVertices == 5);
    HOST_CHECK(Global->dwNumTextureFormats == 5 && !Global->lpTextureFormats);
    HOST_CHECK(Buffers->dwSize == sizeof(*Buffers) && Buffers->dwFlags == 0x1F && !Buffers->Callbacks[4]);
    for (i = 0; i < 5; i++)
    {
        HOST_CHECK(Formats[i].dwSize == sizeof(*Formats) && Formats[i].dwFlags == DDSD_PIXELFORMAT && !Formats[i].lpSurface);
        HOST_CHECK(Formats[i].ddpfPixelFormat.dwRGBBitCount == 16 + i && Formats[i].ddsCaps.dwCaps == DDSCAPS_TEXTURE);
    }
    for (i = 0; i < 3; i++)
    {
        HOST_CHECK(Heaps[i].dwFlags == VIDMEM_ISLINEAR && Heaps[i].fpStart == 0x10000 * (i + 1));
        HOST_CHECK(Heaps[i].fpEnd == 0x10000 * (i + 2) - 1 && Heaps[i].ddsCaps.dwCaps == 0x100 + i);
        HOST_CHECK(Heaps[i].ddsCapsAlt.dwCaps == 0x200 + i && !Heaps[i].lpHeap);
    }
    HOST_CHECK(FourCC[0] == 0xABC0 && FourCC[1] == 0xABC1 && *HeapCount == 3 && *FourCCCount == 2);
    HOST_CHECK(Intact(Callbacks, sizeof(*Callbacks)) && Intact(Global, sizeof(*Global)) && Intact(Buffers, sizeof(*Buffers)));
    HOST_CHECK(Intact(Formats, 5 * sizeof(*Formats)) && Intact(Heaps, 3 * sizeof(*Heaps)) && Intact(FourCC, 8));

    Args[4] = 0;
    memset(Formats, 0, 5 * sizeof(*Formats));
    HOST_CHECK(wow64_NtGdiDdQueryDirectDrawObject(Args) == TRUE);
    HOST_CHECK(Formats[4].ddpfPixelFormat.dwRGBBitCount == 20);

    Kernel.Heaps = Kernel.Formats = 0;
    HOST_CHECK(wow64_NtGdiDdQueryDirectDrawObject(Args) == TRUE && *HeapCount == 0);

    Kernel.Heaps = Kernel.Formats = 2;
    memset(Hal, 0x77, sizeof(*Hal));
    AllocationFails = TRUE;
    HOST_CHECK(wow64_NtGdiDdQueryDirectDrawObject(Args) == FALSE && Hal->dwSize == 0x77777777);
    AllocationFails = FALSE;
    Kernel.Result = 0;
    HOST_CHECK(wow64_NtGdiDdQueryDirectDrawObject(Args) == FALSE && Hal->dwSize == 0x77777777);
    Args[6] = Args[8] = 0;
    HOST_CHECK(wow64_NtGdiDdQueryDirectDrawObject(Args) == FALSE && Hal->dwSize == 0x77777777);
}

static void TestContext(void)
{
    D3DNTHAL_CONTEXTCREATEDATA32 *Create;
    D3DNTHAL_CONTEXTDESTROYDATA32 *Destroy;
    D3DNTHAL_VALIDATETEXTURESTAGESTATEDATA32 *Validate;

    Begin();
    Create = NEW(D3DNTHAL_CONTEXTCREATEDATA32);
    Create->dwhContext = 4;
    Create->dwPID = 99;
    Args[0] = 0x100; Args[1] = 0x200; Args[3] = Low(Create);
    HOST_CHECK(wow64_NtGdiD3dContextCreate(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Handles[0] == OBJECT && Kernel.Handles[1] == ULongToPtr(0x200) && Kernel.Handles[2] == NULL);
    HOST_CHECK(Kernel.Context.dwhContext == 4 && Kernel.Context.dwPID == 99);
    HOST_CHECK(Create->dwhContext == HIGH_HANDLE && Create->ddrval == DD_OK && Intact(Create, sizeof(*Create)));

    Create->dwhContext = 4;
    Kernel.hr = DDERR_UNSUPPORTED;
    HOST_CHECK(wow64_NtGdiD3dContextCreate(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Create->dwhContext == 4 && Create->ddrval == DDERR_UNSUPPORTED);

    Destroy = NEW(D3DNTHAL_CONTEXTDESTROYDATA32);
    Destroy->dwhContext = HIGH_HANDLE;
    Args[0] = Low(Destroy);
    HOST_CHECK(wow64_NtGdiD3dContextDestroy(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Destroy.dwhContext == HIGH_HANDLE && Destroy->ddrval == DDERR_UNSUPPORTED && Intact(Destroy, sizeof(*Destroy)));

    Validate = NEW(D3DNTHAL_VALIDATETEXTURESTAGESTATEDATA32);
    Validate->dwhContext = 0x222;
    Args[0] = Low(Validate);
    HOST_CHECK(wow64_NtGdiD3dValidateTextureStageState(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Destroy.dwhContext == 0x222 && Validate->dwNumPasses == 2 && Validate->ddrval == DDERR_UNSUPPORTED);
    HOST_CHECK(Intact(Validate, sizeof(*Validate)));
}

static void TestDraw(void)
{
    D3DNTHAL_DRAWPRIMITIVES2DATA32 *Data;
    ULONG *Address;
    DWORD *Size;

    Begin();
    Data = NEW(D3DNTHAL_DRAWPRIMITIVES2DATA32);
    Data->dwhContext = HIGH_HANDLE; Data->dwFlags = D3DNTHALDP2_USERMEMVERTICES; Data->dwVertexType = 0x1C4;
    Data->dwCommandOffset = 1; Data->dwCommandLength = 2; Data->lpVertices = 0x90000010; Data->dwVertexOffset = 3;
    Data->dwVertexLength = 4; Data->dwReqVertexBufSize = 5; Data->dwReqCommandBufSize = 6; Data->lpdwRStates = 0x90000020;
    Data->dwVertexSize = 32;
    Args[0] = 0x200; Args[1] = 0x201; Args[2] = Low(Data);
    HOST_CHECK(wow64_NtGdiD3dDrawPrimitives2(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Handles[0] == ULongToPtr(0x200) && Kernel.Handles[1] == ULongToPtr(0x201));
    HOST_CHECK(!Kernel.Pointers[0] && !Kernel.Pointers[1]);
    HOST_CHECK(Kernel.Draw.dwhContext == HIGH_HANDLE && Kernel.Draw.dwFlags == D3DNTHALDP2_USERMEMVERTICES);
    HOST_CHECK(Kernel.Draw.dwVertexType == 0x1C4 && Kernel.Draw.dwCommandOffset == 1 && Kernel.Draw.dwCommandLength == 2);
    HOST_CHECK(Kernel.Draw.lpVertices == ULongToPtr(0x90000010) && Kernel.Draw.dwVertexOffset == 3 && Kernel.Draw.dwVertexLength == 4);
    HOST_CHECK(Kernel.Draw.dwReqVertexBufSize == 5 && Kernel.Draw.dwReqCommandBufSize == 6);
    HOST_CHECK(Kernel.Draw.lpdwRStates == ULongToPtr(0x90000020) && Kernel.Draw.dwVertexSize == 32);
    HOST_CHECK(Data->ddrval == DD_OK && Data->dwErrorOffset == 0x99 && Data->lpVertices == 0x90000010 && Intact(Data, sizeof(*Data)));

    Address = User(2 * sizeof(ULONG));
    Size = User(2 * sizeof(DWORD));
    Address[0] = 0x11; Address[1] = 0x22;
    Args[3] = Low(&Address[0]); Args[4] = Low(&Size[0]); Args[5] = Low(&Address[1]); Args[6] = Low(&Size[1]);
    HOST_CHECK(wow64_NtGdiD3dDrawPrimitives2(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Address[0] == 0x11 && Address[1] == 0x22 && !Size[1]);
    Kernel.Swaps = TRUE;
    HOST_CHECK(wow64_NtGdiD3dDrawPrimitives2(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Address[0] == 0x4440000 && Address[1] == 0x5550000 && Size[1] == 0x8000 && Intact(Address, 2 * sizeof(ULONG)));
}

static void CheckHandles(NTSTATUS (WINAPI *Call)(UINT *), unsigned int Count)
{
    static const UINT Values[] = { 0x100, 0x201, 0x302 };
    unsigned int i;

    Begin();
    Kernel.Result = 0x5A;
    memcpy(Args, Values, sizeof(Values));
    HOST_CHECK((UINT)Call(Args) == 0x5A && Kernel.Calls == 1);
    for (i = 0; i < Count; i++)
        HOST_CHECK(Kernel.Handles[i] == ULongToPtr(Values[i]));
}

static void TestHandles(void)
{
    CheckHandles(wow64_NtGdiDdCreateDirectDrawObject, 1);
    CheckHandles(wow64_NtGdiDdDeleteDirectDrawObject, 1);
    CheckHandles(wow64_NtGdiDdDeleteSurfaceObject, 1);
    CheckHandles(wow64_NtGdiDdDestroySurface, 2);
    CheckHandles(wow64_NtGdiDdDestroyD3DBuffer, 1);
    CheckHandles(wow64_NtGdiDdAttachSurface, 2);
    CheckHandles(wow64_NtGdiDdUnattachSurface, 2);
    CheckHandles(wow64_NtGdiDdCreateSurfaceEx, 3);
    CheckHandles(wow64_NtGdiDdReenableDirectDrawObject, 2);
    CheckHandles(wow64_NtGdiDdResetVisrgn, 2);
    CheckHandles(wow64_NtGdiDdGetDC, 2);
    CheckHandles(wow64_NtGdiDdReleaseDC, 1);
    CheckHandles(wow64_NtGdiDdGetDxHandle, 3);
    CheckHandles(wow64_NtGdiDdSetGammaRamp, 3);
    CheckHandles(wow64_NtGdiD3dContextDestroyAll, 1);
}

#define SAME(a, b, Field) HOST_CHECK_MSG(sizeof((a)->Field) == sizeof((b)->Field) && !memcmp(&(a)->Field, &(b)->Field, sizeof((a)->Field)), "%s", #Field)

static void CheckDesc(const DDSURFACEDESC *Desc, const DDSURFACEDESC32 *Desc32)
{
    SAME(Desc, Desc32, dwFlags);
    SAME(Desc, Desc32, dwHeight);
    SAME(Desc, Desc32, dwWidth);
    SAME(Desc, Desc32, lPitch);
    SAME(Desc, Desc32, dwBackBufferCount);
    SAME(Desc, Desc32, dwMipMapCount);
    SAME(Desc, Desc32, dwAlphaBitDepth);
    SAME(Desc, Desc32, dwReserved);
    HOST_CHECK(PtrToUlong(Desc->lpSurface) == Desc32->lpSurface && Desc32->lpSurface);
    SAME(Desc, Desc32, ddckCKDestOverlay);
    SAME(Desc, Desc32, ddckCKDestBlt);
    SAME(Desc, Desc32, ddckCKSrcOverlay);
    SAME(Desc, Desc32, ddckCKSrcBlt);
    SAME(Desc, Desc32, ddpfPixelFormat);
    SAME(Desc, Desc32, ddsCaps);
}

static void CheckGlobal(const DD_SURFACE_GLOBAL *Global, const DD_SURFACE_GLOBAL32 *Global32)
{
    SAME(Global, Global32, dwBlockSizeY);
    SAME(Global, Global32, dwUserMemSize);
    HOST_CHECK(Global->fpVidMem == Global32->fpVidMem && Global->fpHeapOffset == Global32->fpHeapOffset);
    SAME(Global, Global32, lPitch);
    SAME(Global, Global32, yHint);
    SAME(Global, Global32, xHint);
    SAME(Global, Global32, wHeight);
    SAME(Global, Global32, wWidth);
    HOST_CHECK(Global->dwReserved1 == Global32->dwReserved1 && Global32->dwReserved1);
    SAME(Global, Global32, ddpfSurface);
    HOST_CHECK(Global->hCreatorProcess == LongToHandle(Global32->hCreatorProcess));
}

static void TestSurfaceFields(void)
{
    ULONG *Old, *New;
    DDSURFACEDESC32 *Desc;
    DD_SURFACE_GLOBAL32 *Global, Before;
    DD_SURFACE_LOCAL32 *Local;
    DD_SURFACE_MORE32 *More;
    DD_CREATESURFACEDATA32 *Data;

    Begin();
    Old = NEW(ULONG);
    New = NEW(ULONG);
    Desc = NEW(DDSURFACEDESC32);
    Global = NEW(DD_SURFACE_GLOBAL32);
    Local = NEW(DD_SURFACE_LOCAL32);
    More = NEW(DD_SURFACE_MORE32);
    Data = NEW(DD_CREATESURFACEDATA32);
    Fill(Desc, sizeof(*Desc));
    Fill(Global, sizeof(*Global));
    Fill(Local, sizeof(*Local));
    Fill(More, sizeof(*More));
    Before = *Global;
    Data->dwSCnt = 1;
    Data->ddRVal = 0x77;
    Args[0] = 0x100; Args[1] = Low(Old); Args[2] = Low(Desc); Args[3] = Low(Global); Args[4] = Low(Local); Args[5] = Low(More);
    Args[6] = Low(Data); Args[7] = Low(New);
    HOST_CHECK(wow64_NtGdiDdCreateSurface(Args) == DDHAL_DRIVER_HANDLED);
    HOST_CHECK(Kernel.Create.ddRVal == 0x77 && !Kernel.Stale);
    CheckDesc(&Kernel.Desc, Desc);
    CheckGlobal(&Kernel.Global[0], &Before);
    SAME(&Kernel.Local[0], Local, dwFlags);
    SAME(&Kernel.Local[0], Local, ddckCKSrcBlt);
    SAME(&Kernel.Local[0], Local, ddckCKDestBlt);
    SAME(&Kernel.Local[0], Local, rcOverlaySrc);
    HOST_CHECK(!Kernel.Local[0].lpGbl && !Kernel.Local[0].lpSurfMore);
    SAME(&Kernel.More[0], More, dwMipMapCount);
    SAME(&Kernel.More[0], More, dwOverlayFlags);
    SAME(&Kernel.More[0], More, dwSurfaceHandle);
    HOST_CHECK(!Kernel.More[0].lpVideoPort);

    memset(Global, 0, sizeof(*Global));
    Kernel.Global[0].fpVidMem = 0x123000;
    Kernel.Global[0].lPitch = -1024;
    Kernel.Global[0].dwUserMemSize = 0x9000;
    Kernel.Global[0].fpHeapOffset = 0x4560;
    surface_global_64to32(Global, &Kernel.Global[0]);
    CheckGlobal(&Kernel.Global[0], Global);
}

static void TestDataFields(void)
{
    DD_CANCREATESURFACEDATA32 *CanCreate;
    DD_LOCKDATA32 *Lock;
    DD_BLTDATA32 *Blt;
    DD_UPDATEOVERLAYDATA32 *Overlay;
    DD_GETDRIVERINFODATA32 *Info;
    D3DNTHAL_CONTEXTCREATEDATA32 *Context;
    D3DNTHAL_DRAWPRIMITIVES2DATA32 *Draw, Asked;
    D3DNTHAL_VALIDATETEXTURESTAGESTATEDATA32 *Validate, Question;

    Begin();
    Kernel.hr = DDERR_GENERIC;
    CanCreate = NEW(DD_CANCREATESURFACEDATA32);
    CanCreate->lpDDSurfaceDesc = Low(NEW(DDSURFACEDESC32));
    CanCreate->ddRVal = 0x71;
    Args[0] = 0x100; Args[1] = Low(CanCreate);
    wow64_NtGdiDdCanCreateSurface(Args);
    HOST_CHECK(Kernel.CanCreate.ddRVal == 0x71);

    Lock = NEW(DD_LOCKDATA32);
    Lock->lpSurfData = 0x90001000;
    Lock->ddRVal = 0x72;
    Args[1] = Low(Lock);
    wow64_NtGdiDdLock(Args);
    HOST_CHECK(Kernel.Lock.lpSurfData == ULongToPtr(0x90001000) && Kernel.Lock.ddRVal == 0x72 && !Kernel.Lock.lpDDSurface);
    HOST_CHECK(Lock->ddRVal == DDERR_GENERIC);

    Blt = NEW(DD_BLTDATA32);
    Fill(Blt, sizeof(*Blt));
    Args[2] = Low(Blt);
    wow64_NtGdiDdBlt(Args);
    SAME(&Kernel.Blt.bltFX, &Blt->bltFX, dwDDROP);
    SAME(&Kernel.Blt.bltFX, &Blt->bltFX, dwRotationAngle);
    SAME(&Kernel.Blt.bltFX, &Blt->bltFX, dwZBufferOpCode);
    SAME(&Kernel.Blt.bltFX, &Blt->bltFX, dwZBufferLow);
    SAME(&Kernel.Blt.bltFX, &Blt->bltFX, dwZBufferHigh);
    SAME(&Kernel.Blt.bltFX, &Blt->bltFX, dwZBufferBaseDest);
    SAME(&Kernel.Blt.bltFX, &Blt->bltFX, dwReserved);
    Blt->ddRVal = 0x73;
    wow64_NtGdiDdBlt(Args);
    HOST_CHECK(Kernel.Blt.ddRVal == 0x73);

    Overlay = NEW(DD_UPDATEOVERLAYDATA32);
    Fill(Overlay, sizeof(*Overlay));
    Overlay->ddRVal = 0x74;
    Args[2] = Low(Overlay);
    wow64_NtGdiDdUpdateOverlay(Args);
    SAME(&Kernel.Overlay.overlayFX, &Overlay->overlayFX, dwAlphaEdgeBlend);
    SAME(&Kernel.Overlay.overlayFX, &Overlay->overlayFX, dwReserved);
    HOST_CHECK(Kernel.Overlay.ddRVal == 0x74);

    Info = NEW(DD_GETDRIVERINFODATA32);
    Info->dwActualSize = 0x31;
    Info->ddRVal = 0x75;
    Args[1] = Low(Info);
    wow64_NtGdiDdGetDriverInfo(Args);
    HOST_CHECK(Kernel.Info.dwActualSize == 0x31 && Kernel.Info.ddRVal == 0x75);

    Context = NEW(D3DNTHAL_CONTEXTCREATEDATA32);
    Context->ddrval = 0x76;
    Args[3] = Low(Context);
    wow64_NtGdiD3dContextCreate(Args);
    HOST_CHECK(Kernel.Context.ddrval == 0x76);
    Args[0] = Low(NEW(D3DNTHAL_CONTEXTDESTROYDATA32));
    ((D3DNTHAL_CONTEXTDESTROYDATA32 *)ULongToPtr(Args[0]))->ddrval = 0x77;
    wow64_NtGdiD3dContextDestroy(Args);
    HOST_CHECK(Kernel.Destroy.ddrval == 0x77);

    Validate = NEW(D3DNTHAL_VALIDATETEXTURESTAGESTATEDATA32);
    Fill(Validate, sizeof(*Validate));
    Question = *Validate;
    Args[0] = Low(Validate);
    wow64_NtGdiD3dValidateTextureStageState(Args);
    SAME(&Kernel.Validate, &Question, dwFlags);
    HOST_CHECK(Kernel.Validate.dwReserved == Question.dwReserved && Question.dwReserved);
    SAME(&Kernel.Validate, &Question, dwNumPasses);
    SAME(&Kernel.Validate, &Question, ddrval);

    memset(Args, 0, sizeof(Args));
    Draw = NEW(D3DNTHAL_DRAWPRIMITIVES2DATA32);
    Fill(Draw, sizeof(*Draw));
    Asked = *Draw;
    Args[2] = Low(Draw);
    wow64_NtGdiD3dDrawPrimitives2(Args);
    SAME(&Kernel.Draw, &Asked, dwErrorOffset);
    HOST_CHECK(!Kernel.Draw.lpDDCommands);
}

static void TestResultsIn(void)
{
    static NTSTATUS (WINAPI *const Calls[])(UINT *) =
    {
        wow64_NtGdiDdUnlock, wow64_NtGdiDdUnlockD3D, wow64_NtGdiDdGetFlipStatus, wow64_NtGdiDdGetScanLine
    };
    DD_WAITFORVERTICALBLANKDATA32 *Wait;
    DD_GETAVAILDRIVERMEMORYDATA32 *Memory;
    DD_SETEXCLUSIVEMODEDATA32 *Exclusive;
    DD_FLIPTOGDISURFACEDATA32 *ToGdi;
    DD_SETOVERLAYPOSITIONDATA32 *Position;
    DD_ADDATTACHEDSURFACEDATA32 *Attach;
    DD_SETCOLORKEYDATA32 *Key;
    DD_GETBLTSTATUSDATA32 *Status;
    DD_FLIPDATA32 *Flip;
    DD_GETSCANLINEDATA32 *Line;
    DD_UNLOCKDATA32 *Unlock;
    DD_GETFLIPSTATUSDATA32 *FlipStatus;
    UINT Data[4];
    unsigned int i;

    Begin();
    Kernel.hr = DDERR_GENERIC;
    Unlock = NEW(DD_UNLOCKDATA32);
    FlipStatus = NEW(DD_GETFLIPSTATUSDATA32);
    Line = NEW(DD_GETSCANLINEDATA32);
    Line->dwScanLine = 9;
    Data[0] = Data[1] = Low(Unlock);
    Data[2] = Low(FlipStatus);
    Data[3] = Low(Line);
    for (i = 0; i < ARRAYSIZE(Calls); i++)
    {
        Unlock->ddRVal = FlipStatus->ddRVal = Line->ddRVal = 0x40 + i;
        Args[1] = Data[i];
        Calls[i](Args);
        HOST_CHECK(Kernel.In == (HRESULT)(0x40 + i));
    }
    HOST_CHECK(Kernel.Line == 9);

    Attach = NEW(DD_ADDATTACHEDSURFACEDATA32);
    Attach->ddRVal = 0x50;
    Args[2] = Low(Attach);
    wow64_NtGdiDdAddAttachedSurface(Args);
    HOST_CHECK(Kernel.In == 0x50);

    Position = NEW(DD_SETOVERLAYPOSITIONDATA32);
    Position->ddRVal = 0x51;
    Args[2] = Low(Position);
    wow64_NtGdiDdSetOverlayPosition(Args);
    HOST_CHECK(Kernel.Position.ddRVal == 0x51);

    Flip = NEW(DD_FLIPDATA32);
    Flip->ddRVal = 0x52;
    Args[4] = Low(Flip);
    wow64_NtGdiDdFlip(Args);
    HOST_CHECK(Kernel.Flip.ddRVal == 0x52);

    Key = NEW(DD_SETCOLORKEYDATA32);
    Key->ddRVal = 0x53;
    Args[1] = Low(Key);
    wow64_NtGdiDdSetColorKey(Args);
    HOST_CHECK(Kernel.Key.ddRVal == 0x53);

    Status = NEW(DD_GETBLTSTATUSDATA32);
    Status->ddRVal = 0x54;
    Args[1] = Low(Status);
    wow64_NtGdiDdGetBltStatus(Args);
    HOST_CHECK(Kernel.Status.ddRVal == 0x54);

    Wait = NEW(DD_WAITFORVERTICALBLANKDATA32);
    Wait->ddRVal = 0x55;
    Wait->bIsInVB = 3;
    Wait->hEvent = 0x1234;
    Args[1] = Low(Wait);
    wow64_NtGdiDdWaitForVerticalBlank(Args);
    HOST_CHECK(Kernel.Wait.ddRVal == 0x55 && Kernel.Wait.bIsInVB == 3 && (DWORD)Kernel.Wait.hEvent == 0x1234);

    Memory = NEW(DD_GETAVAILDRIVERMEMORYDATA32);
    Memory->ddRVal = 0x56;
    Memory->dwTotal = 11;
    Memory->dwFree = 12;
    Args[1] = Low(Memory);
    wow64_NtGdiDdGetAvailDriverMemory(Args);
    HOST_CHECK(Kernel.Memory.ddRVal == 0x56 && Kernel.Memory.dwTotal == 11 && Kernel.Memory.dwFree == 12);

    Exclusive = NEW(DD_SETEXCLUSIVEMODEDATA32);
    Exclusive->ddRVal = 0x57;
    Exclusive->dwReserved = 13;
    Args[1] = Low(Exclusive);
    wow64_NtGdiDdSetExclusiveMode(Args);
    HOST_CHECK(Kernel.Exclusive.ddRVal == 0x57 && Kernel.Exclusive.dwReserved == 13);

    ToGdi = NEW(DD_FLIPTOGDISURFACEDATA32);
    ToGdi->ddRVal = 0x58;
    ToGdi->dwReserved = 14;
    Args[1] = Low(ToGdi);
    wow64_NtGdiDdFlipToGDISurface(Args);
    HOST_CHECK(Kernel.ToGdi.ddRVal == 0x58 && Kernel.ToGdi.dwReserved == 14);
}

static void TestQueryFields(void)
{
    DD_HALINFO32 *Hal;
    D3DNTHAL_GLOBALDRIVERDATA32 *Global;
    DD_D3DBUFCALLBACKS32 *Buffers;
    DDSURFACEDESC32 *Format;
    VIDEOMEMORY32 *Heap;

    Begin();
    Kernel.Pattern = TRUE;
    Kernel.Heaps = Kernel.Formats = 1;
    Hal = NEW(DD_HALINFO32);
    Global = NEW(D3DNTHAL_GLOBALDRIVERDATA32);
    Buffers = NEW(DD_D3DBUFCALLBACKS32);
    Format = NEW(DDSURFACEDESC32);
    Heap = NEW(VIDEOMEMORY32);
    memset(Hal, 0xEE, sizeof(*Hal));
    memset(Global, 0xEE, sizeof(*Global));
    memset(Buffers, 0xEE, sizeof(*Buffers));
    Args[0] = 0x100; Args[1] = Low(Hal); Args[2] = Low(User(12)); Args[4] = Low(Global); Args[5] = Low(Buffers);
    Args[6] = Low(Format); Args[7] = Low(User(4)); Args[8] = Low(Heap); Args[9] = Low(User(4));
    HOST_CHECK(wow64_NtGdiDdQueryDirectDrawObject(Args) == TRUE);
    HOST_CHECK(Hal->vmiData.fpPrimary == (ULONG)Kernel.Hal.vmiData.fpPrimary);
    SAME(&Kernel.Hal, Hal, vmiData.dwFlags);
    SAME(&Kernel.Hal, Hal, vmiData.dwDisplayWidth);
    SAME(&Kernel.Hal, Hal, vmiData.dwDisplayHeight);
    SAME(&Kernel.Hal, Hal, vmiData.lDisplayPitch);
    SAME(&Kernel.Hal, Hal, vmiData.ddpfDisplay);
    SAME(&Kernel.Hal, Hal, vmiData.dwOffscreenAlign);
    SAME(&Kernel.Hal, Hal, vmiData.dwOverlayAlign);
    SAME(&Kernel.Hal, Hal, vmiData.dwTextureAlign);
    SAME(&Kernel.Hal, Hal, vmiData.dwZBufferAlign);
    SAME(&Kernel.Hal, Hal, vmiData.dwAlphaAlign);
    SAME(&Kernel.Hal, Hal, ddCaps);
    HOST_CHECK(!Hal->GetDriverInfo && !Hal->lpD3DGlobalDriverData && !Hal->lpD3DHALCallbacks && !Buffers->Callbacks[4]);
    SAME(&Kernel.Driver, Global, hwCaps);
    SAME(&Kernel.Driver, Global, dwNumVertices);
    HOST_CHECK(!Global->lpTextureFormats);
    CheckDesc(&Kernel.Format, Format);
    SAME(&Kernel.Heap, Heap, dwFlags);
    HOST_CHECK(Heap->fpStart == (ULONG)Kernel.Heap.fpStart && Heap->fpEnd == (ULONG)Kernel.Heap.fpEnd);
    HOST_CHECK(Heap->lpHeap == PtrToUlong(Kernel.Heap.lpHeap) && Heap->lpHeap);

    Args[8] = 0;
    HOST_CHECK(wow64_NtGdiDdQueryDirectDrawObject(Args) == TRUE);
    HOST_CHECK(TempAsked == sizeof(DDSURFACEDESC) && Kernel.Pointers[0] && !Kernel.Pointers[1]);
    Args[6] = 0; Args[8] = Low(Heap);
    HOST_CHECK(wow64_NtGdiDdQueryDirectDrawObject(Args) == TRUE);
    HOST_CHECK(TempAsked == sizeof(VIDEOMEMORY) && !Kernel.Pointers[0] && Kernel.Pointers[1]);
}

int main(void)
{
    Arena = mmap(NULL, ARENA_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (Arena == MAP_FAILED)
        return 1;
    TestCreate();
    TestSurfaceObject();
    TestCanCreate();
    TestLock();
    TestBlt();
    TestOverlay();
    TestStatus();
    TestInfo();
    TestQuery();
    TestContext();
    TestDraw();
    TestHandles();
    TestSurfaceFields();
    TestDataFields();
    TestResultsIn();
    TestQueryFields();
    return HOST_CHECK_DONE();
}
