/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel Direct3D services of an XDDM display driver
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
const GUID GUID_NTCallbacks = { 0x6fe9ecde, 0xdf89, 0x11d1, { 0x9d, 0xb0, 0x00, 0x60, 0x08, 0x27, 0x71, 0xba } };
const GUID GUID_NonLocalVidMemCaps = { 0x86c4fa80, 0x8d84, 0x11d0, { 0x94, 0xe8, 0x00, 0xc0, 0x4f, 0xc3, 0x41, 0x37 } };
const GUID GUID_DDMoreCaps = { 0x880baf30, 0xb030, 0x11d0, { 0x8e, 0xa7, 0x00, 0x60, 0x97, 0x97, 0xea, 0x5b } };
const GUID GUID_DDMoreSurfaceCaps = { 0x3b8a0466, 0xf269, 0x11d1, { 0x88, 0x0b, 0x00, 0xc0, 0x4f, 0xd9, 0x30, 0xc5 } };
const GUID GUID_UpdateNonLocalHeap = { 0x42e02f17, 0x7b41, 0x11d2, { 0x8b, 0xff, 0x00, 0xa0, 0xc9, 0x83, 0xea, 0xf6 } };
const GUID GUID_D3DCallbacks2 = { 0x0ba584e1, 0x70b6, 0x11d0, { 0x88, 0x9d, 0x00, 0xaa, 0x00, 0xbb, 0xb7, 0x6a } };
const GUID GUID_D3DCallbacks3 = { 0xddf41230, 0xec0a, 0x11d0, { 0xa9, 0xb6, 0x00, 0xaa, 0x00, 0xc0, 0x99, 0x3e } };
const GUID GUID_D3DExtendedCaps = { 0x7de41f80, 0x9d93, 0x11d0, { 0x89, 0xab, 0x00, 0xa0, 0xc9, 0x05, 0x41, 0x29 } };
const GUID GUID_ZPixelFormats = { 0x93869880, 0x36cf, 0x11d1, { 0x9b, 0x1b, 0x00, 0xaa, 0x00, 0xbb, 0xb8, 0xae } };
const GUID GUID_D3DParseUnknownCommandCallback = { 0x2e04ffa0, 0x98e4, 0x11d1, { 0x8c, 0xe1, 0x00, 0xa0, 0xc9, 0x06, 0x29, 0xa8 } };
const GUID GUID_DDStereoMode = { 0xf828169c, 0xa8e8, 0x11d2, { 0xa1, 0xf2, 0x00, 0xa0, 0xc9, 0x83, 0xea, 0xf6 } };

#define PITCH 4096
#define VISIBLE (600 * PITCH)
#define TEXTURE (DDSCAPS_TEXTURE | DDSCAPS_MIPMAP)
#define TARGET (DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY | DDSCAPS_3DDEVICE)
#define DEPTH (DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY)
#define FOURCC_DXT1 MAKEFOURCC('D', 'X', 'T', '1')
#define NOT_HANDLED 0x77

enum { NoCallbacks = 1, NoGlobalData = 2, NoDraw = 4, NoSurfaceEx = 8, NoDestroy = 16, WithBuffers = 32 };

int mprotect(void *address, size_t size, int protection);

static struct
{
    LONG Missing;
    LONG cContexts, cContextCreate, cContextDestroy, cDraw, cValidate, cRegister, cForget, cDestroySurface, cDestroyLocal;
    LONG cCreate, cLastChain, cBufferCreate, cBufferDestroy, cBufferLock, cBufferUnlock, cSurfaceLock, bPlace, bOutOfContexts, bZeroHandle;
    LONG cBlt, bPlaceBuffer, bStillDrawing;
    DWORD dwVersion, dwPID, dwFlags, cbCommands, cVertices, cbVertex, dwErrorOffset, dwQueryType, cbQuery;
    ULONG_PTR hContext;
    BYTE Commands[256];
    float flVertex;
    BOOLEAN bOverwrite, bKernelCommands, bVertexSurface, bVertexUser;
    PVOID pvUserCommands;
    FLATPTR fpVertexLast;
    HRESULT hrDraw;
    DWORD cbResponse;
    PVOID pvReadOnly;
    PDD_SURFACE_LOCAL Registered[128];
    PDD_DIRECTDRAW_LOCAL pLocal;
    PFND3DNTPARSEUNKNOWNCOMMAND pfnParse;
} Drv;

typedef struct _TEST_LOCK
{
    LONG Held;
} TEST_LOCK, *PTEST_LOCK;

static EPROCESS ProcessA, ProcessB;
static PEPROCESS pCurrentProcess = &ProcessA;
static LONG cUserBlocks, cSecured, bSecureFails, cErrors, cCritical;
static LONG Allocations;
static TEST_LOCK DevLock;
static PDEVOBJ Pdev;
static LDEVOBJ Display = { .ldevtype = LDEV_DEVICE_DISPLAY };
static BASEOBJECT Font = { .hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_FONT_TYPE };
static DC Screen;
static HRESULT hrCreate;
static DD_SURFACE_GLOBAL agbl[128];

#define DRIVER_CALL() HOST_CHECK(EngIsSemaphoreOwnedByCurrentThread(Pdev.hsemDevLock))

ULONG __cdecl DbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, ...)
{
    cErrors++;
    return 0;
}

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
VOID SOLID_vForgetAll(VOID) { }
PEPROCESS NTAPI IoGetCurrentProcess(VOID) { return pCurrentProcess; }
HANDLE NTAPI PsGetCurrentProcessId(VOID) { return (HANDLE)(ULONG_PTR)(pCurrentProcess == &ProcessA ? 100 : 200); }
VOID NTAPI KeEnterCriticalRegion(VOID) { cCritical++; }
VOID NTAPI KeLeaveCriticalRegion(VOID) { cCritical--; }

VOID NTAPI KeStackAttachProcess(PRKPROCESS Process, PRKAPC_STATE ApcState)
{
    ApcState->Process = &pCurrentProcess->Pcb;
    pCurrentProcess = CONTAINING_RECORD(Process, EPROCESS, Pcb);
}

VOID NTAPI KeUnstackDetachProcess(PRKAPC_STATE ApcState)
{
    pCurrentProcess = CONTAINING_RECORD(ApcState->Process, EPROCESS, Pcb);
}

static BOOLEAN bWow64;
static ULONG_PTR UserZeroBits;

PVOID NTAPI PsGetCurrentProcessWow64Process(VOID) { return bWow64 ? &bWow64 : NULL; }

NTSTATUS NTAPI ZwAllocateVirtualMemory(HANDLE ProcessHandle, PVOID *BaseAddress, ULONG_PTR ZeroBits, PSIZE_T RegionSize,
                                       ULONG AllocationType, ULONG Protect)
{
    UserZeroBits = ZeroBits;
    *BaseAddress = calloc(1, *RegionSize);
    cUserBlocks++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwFreeVirtualMemory(HANDLE ProcessHandle, PVOID *BaseAddress, PSIZE_T RegionSize, ULONG FreeType)
{
    HOST_CHECK(cUserBlocks > 0 && pCurrentProcess == &ProcessA);
    free(*BaseAddress);
    cUserBlocks--;
    return STATUS_SUCCESS;
}

HANDLE APIENTRY EngSecureMem(PVOID Address, ULONG Length)
{
    HOST_CHECK(Address != NULL && Length != 0);
    if (bSecureFails)
        return NULL;
    cSecured++;
    return (HANDLE)&cSecured;
}

HANDLE APIENTRY EngSecureMemForRead(PVOID Address, ULONG Length) { return EngSecureMem(Address, Length); }

VOID APIENTRY EngUnsecureMem(HANDLE hSecure)
{
    HOST_CHECK(hSecure == (HANDLE)&cSecured && cSecured > 0);
    cSecured--;
}

NTSTATUS NTAPI ZwUnmapViewOfSection(HANDLE ProcessHandle, PVOID BaseAddress) { return STATUS_SUCCESS; }
NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval) { return STATUS_SUCCESS; }
HSEMAPHORE APIENTRY EngCreateSemaphore(VOID) { return (HSEMAPHORE)calloc(1, sizeof(TEST_LOCK)); }
VOID APIENTRY EngDeleteSemaphore(HSEMAPHORE hsem) { HOST_CHECK(((PTEST_LOCK)hsem)->Held == 0); free(hsem); }
VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE hsem) { ((PTEST_LOCK)hsem)->Held++; }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE hsem) { HOST_CHECK(((PTEST_LOCK)hsem)->Held > 0); ((PTEST_LOCK)hsem)->Held--; }
BOOL APIENTRY EngIsSemaphoreOwnedByCurrentThread(HSEMAPHORE hsem) { return ((PTEST_LOCK)hsem)->Held != 0; }
VOID NTAPI PDEVOBJ_vRelease(PPDEVOBJ ppdev) { HOST_CHECK(ppdev->cPdevRefs > 1); ppdev->cPdevRefs--; }
PGDIOBJ NTAPI GDIOBJ_LockObject(HGDIOBJ hobj, UCHAR objt) { return (PGDIOBJ)hobj; }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ pobj) { }
BOOL APIENTRY NtGdiSetDeviceGammaRamp(HDC hdc, LPVOID lpGammaRamp) { return FALSE; }
BOOL NTAPI MouseSafetyOnDrawStart(PPDEVOBJ ppdev, LONG x1, LONG y1, LONG x2, LONG y2) { return TRUE; }
BOOL NTAPI MouseSafetyOnDrawEnd(PPDEVOBJ ppdev, BOOL Wrote) { return TRUE; }
ULONG DEVBMP_cConvertAllToDib(PPDEVOBJ ppdev) { return 1; }

DWORD APIENTRY EngDeviceIoControl(HANDLE hDevice, DWORD dwIoControlCode, LPVOID lpInBuffer, DWORD cjInBufferSize,
                                  LPVOID lpOutBuffer, DWORD cjOutBufferSize, LPDWORD lpBytesReturned)
{
    return ERROR_NOT_SUPPORTED;
}

static DWORD APIENTRY HalContextCreate(LPD3DNTHAL_CONTEXTCREATEDATA p)
{
    DRIVER_CALL();
    HOST_CHECK(p->lpDDLcl->lpGbl == &Pdev.pDirectDraw->ddGlobal && p->lpDDLcl->lpGbl->dhpdev == Pdev.dhpdev);
    HOST_CHECK(p->lpDDSLcl->lpGbl->wWidth != 0 && (p->lpDDSLcl->ddsCaps.dwCaps & DDSCAPS_3DDEVICE));
    Drv.cContextCreate++;
    Drv.dwVersion = (DWORD)p->dwhContext;
    Drv.dwPID = p->dwPID;
    p->ddrval = Drv.bOutOfContexts ? D3DNTHAL_OUTOFCONTEXTS : DD_OK;
    if (p->ddrval == DD_OK)
    {
        Drv.cContexts += !Drv.bZeroHandle;
        p->dwhContext = Drv.bZeroHandle ? 0 : 0x700 + Drv.cContextCreate;
        Drv.hContext = p->dwhContext;
    }
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalContextDestroy(LPD3DNTHAL_CONTEXTDESTROYDATA p)
{
    DRIVER_CALL();
    HOST_CHECK(p->dwhContext > 0x700 && p->dwhContext < 0x800);
    Drv.cContextDestroy++;
    Drv.cContexts--;
    p->ddrval = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalDraw(LPD3DNTHAL_DRAWPRIMITIVES2DATA p)
{
    PBYTE pjCommands = (PBYTE)p->lpDDCommands->lpGbl->fpVidMem + p->dwCommandOffset, pjVertices = NULL;

    DRIVER_CALL();
    HOST_CHECK(p->dwhContext == Drv.hContext);
    HOST_CHECK(p->lpDDCommands->ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY);
    HOST_CHECK(p->lpDDCommands->lpGbl->lPitch >= (LONG)(p->dwCommandOffset + p->dwCommandLength));
    HOST_CHECK(p->lpdwRStates != NULL);
    memset(p->lpdwRStates, 0xaa, (D3DNTHAL_TSS_RENDERSTATEBASE + D3DNTHAL_TSS_MAXSTAGES * D3DNTHAL_TSS_STATESPERSTAGE) * sizeof(DWORD));
    Drv.cDraw++;
    Drv.dwFlags = p->dwFlags;
    Drv.cbCommands = p->dwCommandLength;
    Drv.cVertices = p->dwVertexLength;
    Drv.cbVertex = p->dwVertexSize;
    Drv.bVertexSurface = Drv.bVertexUser = FALSE;
    if (Drv.bOverwrite)
        memset(Drv.pvUserCommands, 0xff, p->dwCommandLength);
    memcpy(Drv.Commands, pjCommands, min(p->dwCommandLength, sizeof(Drv.Commands)));
    if (p->dwFlags & D3DNTHALDP2_USERMEMVERTICES)
    {
        HOST_CHECK_MSG(p->dwVertexLength == 0 || cSecured > 0, "user vertices are secured during the call");
        Drv.bVertexUser = TRUE;
        pjVertices = (PBYTE)p->lpVertices + p->dwVertexOffset;
    }
    else if (p->lpDDVertex != NULL)
    {
        Drv.bVertexSurface = TRUE;
        pjVertices = (PBYTE)p->lpDDVertex->lpGbl->fpVidMem + p->dwVertexOffset;
        if (p->dwFlags & D3DNTHALDP2_SWAPVERTEXBUFFER)
            p->lpDDVertex->lpGbl->fpVidMem = 0x720000;
    }
    if (pjVertices != NULL && p->dwVertexLength != 0 && !Drv.bPlaceBuffer)
        Drv.flVertex = *(float *)pjVertices;
    p->ddrval = Drv.hrDraw;
    p->dwErrorOffset = Drv.dwErrorOffset + p->dwCommandOffset;
    if (Drv.cbResponse != 0)
    {
        memset((PVOID)p->lpDDCommands->lpGbl->fpVidMem, 0x77, min(Drv.cbResponse, (DWORD)p->lpDDCommands->lpGbl->lPitch));
        p->dwErrorOffset = Drv.cbResponse;
    }
    if (Drv.pvReadOnly != NULL)
        HOST_CHECK(mprotect(Drv.pvReadOnly, 0x1000, 1) == 0);
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalValidate(LPD3DNTHAL_VALIDATETEXTURESTAGESTATEDATA p)
{
    DRIVER_CALL();
    HOST_CHECK(p->dwhContext == Drv.hContext && p->dwFlags == 0 && p->dwReserved == 0);
    Drv.cValidate++;
    p->dwNumPasses = 2;
    p->ddrval = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalSurfaceEx(PDD_CREATESURFACEEXDATA p)
{
    PDD_SURFACE_LOCAL apList[128];
    ULONG c = 0, i, j;
    PDD_ATTACHLIST pa;

    DRIVER_CALL();
    HOST_CHECK(p->dwFlags == 0 && p->lpDDLcl->lpGbl == &Pdev.pDirectDraw->ddGlobal);
    HOST_CHECK(Drv.pLocal == NULL || Drv.pLocal == p->lpDDLcl);
    Drv.pLocal = p->lpDDLcl;
    apList[c++] = p->lpDDSLcl;
    for (i = 0; i < c; i++)
    {
        for (pa = apList[i]->lpAttachList; pa != NULL; pa = pa->lpLink)
        {
            for (j = 0; j < c && apList[j] != pa->lpAttached; j++)
                ;
            if (j == c && c < RTL_NUMBER_OF(apList))
                apList[c++] = pa->lpAttached;
        }
        j = apList[i]->lpSurfMore->dwSurfaceHandle;
        HOST_CHECK(j < RTL_NUMBER_OF(Drv.Registered));
        if (apList[i]->lpGbl->fpVidMem != 0)
        {
            Drv.cRegister++;
            Drv.Registered[j] = apList[i];
        }
        else
        {
            Drv.cForget++;
            HOST_CHECK(Drv.Registered[j] == apList[i] && c == 1);
            Drv.Registered[j] = NULL;
        }
    }
    p->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalDestroyLocal(PDD_DESTROYDDLOCALDATA p)
{
    DRIVER_CALL();
    HOST_CHECK(p->pDDLcl == Drv.pLocal);
    Drv.cDestroyLocal++;
    Drv.pLocal = NULL;
    p->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalCreate(PDD_CREATESURFACEDATA p)
{
    DWORD i;

    DRIVER_CALL();
    Drv.cCreate++;
    Drv.cLastChain = p->dwSCnt;
    p->ddRVal = DD_OK;
    if (!Drv.bPlace)
        return DDHAL_DRIVER_NOTHANDLED;
    for (i = 0; i < p->dwSCnt; i++)
        p->lplpSList[i]->lpGbl->fpVidMem = 0x700000 + i * 0x1000;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalDestroy(PDD_DESTROYSURFACEDATA p)
{
    DWORD i;

    DRIVER_CALL();
    Drv.cDestroySurface++;
    for (i = 0; i < RTL_NUMBER_OF(Drv.Registered); i++)
    {
        if (Drv.Registered[i] == p->lpDDSurface)
            Drv.Registered[i] = NULL;
    }
    p->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalBlt(PDD_BLTDATA p) { Drv.cBlt++; p->ddRVal = DD_OK; return DDHAL_DRIVER_HANDLED; }

static DWORD APIENTRY HalLock(PDD_LOCKDATA p)
{
    Drv.cSurfaceLock++;
    return DDHAL_DRIVER_NOTHANDLED;
}

static DWORD APIENTRY HalMapMemory(PDD_MAPMEMORYDATA p)
{
    p->fpProcess = p->bMap ? 0x40000000 : 0;
    p->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalBufferCreate(PDD_CREATESURFACEDATA p)
{
    DRIVER_CALL();
    HOST_CHECK(p->dwSCnt == 1 && (p->lplpSList[0]->ddsCaps.dwCaps & DDSCAPS_EXECUTEBUFFER));
    Drv.cBufferCreate++;
    p->ddRVal = DD_OK;
    if (!Drv.bPlaceBuffer)
        return DDHAL_DRIVER_NOTHANDLED;
    p->lplpSList[0]->lpGbl->fpVidMem = 0x710000;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalBufferDestroy(PDD_DESTROYSURFACEDATA p) { Drv.cBufferDestroy++; p->ddRVal = DD_OK; return DDHAL_DRIVER_HANDLED; }

static DWORD APIENTRY HalBufferLock(PDD_LOCKDATA p)
{
    Drv.cBufferLock++;
    p->lpSurfData = (PVOID)(p->fpProcess + p->lpDDSurface->lpGbl->fpVidMem);
    p->ddRVal = Drv.bStillDrawing ? DDERR_WASSTILLDRAWING : DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY HalBufferUnlock(PDD_UNLOCKDATA p) { Drv.cBufferUnlock++; p->ddRVal = DD_OK; return DDHAL_DRIVER_HANDLED; }

static VOID Answer(PDD_GETDRIVERINFODATA p, const VOID *pv, DWORD cj)
{
    memcpy(p->lpvData, pv, min(cj, p->dwExpectedSize));
    p->dwActualSize = cj;
    p->ddRVal = DD_OK;
}

static DWORD APIENTRY HalInfo(PDD_GETDRIVERINFODATA p)
{
    DRIVER_CALL();
    p->ddRVal = DDERR_CURRENTLYNOTAVAIL;
    if (IsEqualGUID(&p->guidInfo, &GUID_D3DCallbacks3))
    {
        D3DNTHAL_CALLBACKS3 cb = { sizeof(cb) };

        cb.dwFlags = D3DNTHAL3_CB32_VALIDATETEXTURESTAGESTATE | ((Drv.Missing & NoDraw) ? 0 : D3DNTHAL3_CB32_DRAWPRIMITIVES2);
        cb.ValidateTextureStageState = HalValidate;
        cb.DrawPrimitives2 = HalDraw;
        Answer(p, &cb, sizeof(cb));
    }
    else if (IsEqualGUID(&p->guidInfo, &GUID_Miscellaneous2Callbacks))
    {
        DD_MISCELLANEOUS2CALLBACKS cb = { sizeof(cb) };

        cb.dwFlags = DDHAL_MISC2CB32_DESTROYDDLOCAL | ((Drv.Missing & NoSurfaceEx) ? 0 : DDHAL_MISC2CB32_CREATESURFACEEX);
        cb.CreateSurfaceEx = HalSurfaceEx;
        cb.DestroyDDLocal = HalDestroyLocal;
        Answer(p, &cb, sizeof(cb));
    }
    else if (IsEqualGUID(&p->guidInfo, &GUID_D3DExtendedCaps))
    {
        D3DNTHAL_D3DEXTENDEDCAPS Caps = { sizeof(Caps) };

        Caps.dwMaxTextureWidth = 2048;
        Answer(p, &Caps, sizeof(Caps));
    }
    else if (IsEqualGUID(&p->guidInfo, &GUID_ZPixelFormats))
    {
        struct { DWORD c; DDPIXELFORMAT pf[2]; } z = { 2 };

        z.pf[1].dwZBufferBitDepth = 24;
        Answer(p, &z, sizeof(z));
    }
    else if (IsEqualGUID(&p->guidInfo, &GUID_D3DParseUnknownCommandCallback))
    {
        Drv.pfnParse = p->lpvData;
        p->ddRVal = DD_OK;
    }
    else if (IsEqualGUID(&p->guidInfo, &GUID_DDStereoMode))
    {
        DWORD adw[4];

        memcpy(adw, p->lpvData, sizeof(adw));
        HOST_CHECK(adw[1] == 0xffffffff && adw[3] == p->dwExpectedSize);
        Drv.dwQueryType = adw[2];
        Drv.cbQuery = adw[3];
        memset(p->lpvData, 0x5a, p->dwExpectedSize);
        p->dwActualSize = p->dwExpectedSize;
        p->ddRVal = DD_OK;
    }
    return DDHAL_DRIVER_HANDLED;
}

static BOOL APIENTRY HalEnable(DHPDEV dhpdev, DD_CALLBACKS *pc, DD_SURFACECALLBACKS *ps, DD_PALETTECALLBACKS *pp)
{
    pc->dwFlags = DDHAL_CB32_CREATESURFACE | DDHAL_CB32_MAPMEMORY;
    pc->CreateSurface = HalCreate;
    pc->MapMemory = HalMapMemory;
    ps->dwFlags = DDHAL_SURFCB32_DESTROYSURFACE | DDHAL_SURFCB32_BLT | DDHAL_SURFCB32_LOCK;
    ps->DestroySurface = HalDestroy;
    ps->Blt = HalBlt;
    ps->Lock = HalLock;
    return TRUE;
}

static VOID APIENTRY HalDisable(DHPDEV dhpdev)
{
    HOST_CHECK_MSG(Drv.cContexts == 0, "%d contexts outlive DirectDraw", Drv.cContexts);
}

static BOOL APIENTRY HalInfoQuery(DHPDEV dhpdev, DD_HALINFO *ph, DWORD *pcHeaps, VIDEOMEMORY *pvm, DWORD *pc4, DWORD *p4)
{
    static DDSURFACEDESC aFormats[3];
    static D3DNTHAL_GLOBALDRIVERDATA Global;
    static D3DNTHAL_CALLBACKS Callbacks;
    static DD_D3DBUFCALLBACKS Buffers;

    aFormats[0].dwSize = aFormats[1].dwSize = aFormats[2].dwSize = sizeof(DDSURFACEDESC);
    aFormats[2].ddpfPixelFormat.dwFourCC = FOURCC_DXT1;
    RtlZeroMemory(&Global, sizeof(Global));
    Global.dwSize = sizeof(Global);
    Global.hwCaps.dwSize = sizeof(Global.hwCaps);
    Global.hwCaps.dwDevCaps = D3DDEVCAPS_DRAWPRIMITIVES2;
    Global.dwNumTextureFormats = 3;
    Global.lpTextureFormats = aFormats;
    RtlZeroMemory(&Callbacks, sizeof(Callbacks));
    Callbacks.dwSize = sizeof(Callbacks);
    Callbacks.ContextCreate = HalContextCreate;
    Callbacks.ContextDestroy = (Drv.Missing & NoDestroy) ? NULL : HalContextDestroy;
    Buffers.dwSize = sizeof(Buffers);
    Buffers.dwFlags = DDHAL_EXEBUFCB32_CREATEEXEBUF | DDHAL_EXEBUFCB32_DESTROYEXEBUF | DDHAL_EXEBUFCB32_LOCKEXEBUF | DDHAL_EXEBUFCB32_UNLOCKEXEBUF;
    Buffers.CreateD3DBuffer = HalBufferCreate;
    Buffers.DestroyD3DBuffer = HalBufferDestroy;
    Buffers.LockD3DBuffer = HalBufferLock;
    Buffers.UnlockD3DBuffer = HalBufferUnlock;

    ph->dwSize = sizeof(*ph);
    ph->dwFlags = DDHALINFO_GETDRIVERINFOSET;
    ph->GetDriverInfo = HalInfo;
    ph->ddCaps.dwCaps = DDCAPS_BLT | DDCAPS_3D | DDCAPS_CANBLTSYSMEM;
    ph->lpD3DGlobalDriverData = (Drv.Missing & NoGlobalData) ? NULL : &Global;
    ph->lpD3DHALCallbacks = (Drv.Missing & NoCallbacks) ? NULL : &Callbacks;
    ph->lpD3DBufCallbacks = (Drv.Missing & WithBuffers) ? &Buffers : NULL;
    ph->vmiData.dwDisplayWidth = 800;
    ph->vmiData.dwDisplayHeight = 600;
    ph->vmiData.lDisplayPitch = PITCH;
    ph->vmiData.dwOffscreenAlign = ph->vmiData.dwTextureAlign = ph->vmiData.dwZBufferAlign = 16;
    ph->vmiData.ddpfDisplay.dwSize = sizeof(DDPIXELFORMAT);
    ph->vmiData.ddpfDisplay.dwFlags = DDPF_RGB;
    ph->vmiData.ddpfDisplay.dwRGBBitCount = 32;
    *pcHeaps = 1;
    *pc4 = 0;
    if (pvm)
    {
        pvm[0].dwFlags = VIDMEM_ISRECTANGULAR;
        pvm[0].fpStart = VISIBLE;
        pvm[0].dwWidth = PITCH;
        pvm[0].dwHeight = 400;
    }
    return TRUE;
}

static HANDLE Start(LONG Missing)
{
    RtlZeroMemory(&Pdev, sizeof(Pdev));
    RtlZeroMemory(&Drv, sizeof(Drv));
    Drv.Missing = Missing;
    cErrors = 0;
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
    return NtGdiDdCreateDirectDrawObject((HDC)&Screen);
}

static VOID Finish(const char *Case)
{
    ULONG i;

    DDRAW_vCleanupProcess();
    DDRAW_vDetachDevice(&Pdev);
    if (gpDdHandles)
        ExFreePoolWithTag(gpDdHandles, GDITAG_DDRAW);
    gpDdHandles = NULL;
    gcDdHandles = 0;
    for (i = 0; i < RTL_NUMBER_OF(Drv.Registered); i++)
        HOST_CHECK_MSG(Drv.Registered[i] == NULL, "%s: the driver still knows surface %u", Case, i);
    HOST_CHECK_MSG(Drv.cContexts == 0 && Drv.pLocal == NULL, "%s: %d driver contexts left", Case, Drv.cContexts);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Allocations, "%s: %d pool blocks left", Case,
                   (LONG)(HostPoolAllocations - HostPoolFrees) - Allocations);
    HOST_CHECK_MSG(cUserBlocks == 0 && cSecured == 0, "%s: %d user blocks, %d secured", Case, cUserBlocks, cSecured);
    HOST_CHECK_MSG(cErrors == 0 && cCritical == 0 && DevLock.Held == 0 && Pdev.cPdevRefs == 1, "%s: errors or locks left", Case);
}

typedef struct _LEVEL
{
    DWORD dwCaps, dwCaps2, dwDepth, cx, cy, dwHandle, dwFourCC;
} LEVEL;

static BOOLEAN CreateChain(HANDLE hdd, const LEVEL *pLevels, DWORD c, HANDLE *ph)
{
    DD_CREATESURFACEDATA Data = { 0 };
    DDSURFACEDESC Desc = { 0 };
    DD_SURFACE_LOCAL l[128] = { { 0 } };
    DD_SURFACE_MORE m[128] = { { 0 } };
    HANDLE hOld[128];
    DWORD i;

    memcpy(hOld, ph, c * sizeof(*ph));
    memset(agbl, 0, sizeof(agbl));
    Desc.dwSize = sizeof(Desc);
    Data.dwSCnt = c;
    for (i = 0; i < c; i++)
    {
        agbl[i].wWidth = pLevels[i].cx;
        agbl[i].wHeight = pLevels[i].cy;
        l[i].ddsCaps.dwCaps = pLevels[i].dwCaps;
        m[i].ddsCapsEx.dwCaps2 = pLevels[i].dwCaps2;
        m[i].ddsCapsEx.dwVolumeDepth = pLevels[i].dwDepth;
        m[i].dwSurfaceHandle = pLevels[i].dwHandle;
        if (pLevels[i].dwFourCC)
        {
            l[i].dwFlags = DDRAWISURF_HASPIXELFORMAT;
            agbl[i].ddpfSurface.dwSize = sizeof(DDPIXELFORMAT);
            agbl[i].ddpfSurface.dwFlags = DDPF_FOURCC;
            agbl[i].ddpfSurface.dwFourCC = pLevels[i].dwFourCC;
        }
    }
    hrCreate = NOT_HANDLED;
    if (NtGdiDdCreateSurface(hdd, hOld, &Desc, agbl, l, m, &Data, ph) == DDHAL_DRIVER_HANDLED)
        hrCreate = Data.ddRVal;
    return hrCreate == DD_OK;
}

static HANDLE Create(HANDLE hdd, DWORD dwCaps, DWORD cx, DWORD cy, DWORD dwHandle)
{
    LEVEL Level = { dwCaps, 0, 0, cx, cy, dwHandle, 0 };
    HANDLE h = NULL;

    return CreateChain(hdd, &Level, 1, &h) ? h : NULL;
}

static HANDLE CreateBuffer(HANDLE hdd, DWORD dwCaps, DWORD dwCaps2, DWORD cj, DD_SURFACE_GLOBAL *pg)
{
    DD_CREATESURFACEDATA Data = { 0 };
    DDSURFACEDESC Desc = { 0 };
    DD_SURFACE_LOCAL l = { 0 };
    DD_SURFACE_MORE m = { 0 };
    HANDLE hOld = NULL, h = NULL;

    RtlZeroMemory(pg, sizeof(*pg));
    pg->dwLinearSize = cj;
    l.ddsCaps.dwCaps = dwCaps;
    m.ddsCapsEx.dwCaps2 = dwCaps2;
    Data.dwSCnt = 1;
    Desc.dwSize = sizeof(Desc);
    hrCreate = NOT_HANDLED;
    if (NtGdiDdCreateD3DBuffer(hdd, &hOld, &Desc, pg, &l, &m, &Data, &h) == DDHAL_DRIVER_HANDLED)
        hrCreate = Data.ddRVal;
    return hrCreate == DD_OK ? h : NULL;
}

static ULONG_PTR CreateContextVersion(HANDLE hdd, HANDLE hColor, HANDLE hDepth, DWORD dwVersion, HRESULT *phr)
{
    D3DNTHAL_CONTEXTCREATEI Data = { 0 };

    Data.dwhContext = dwVersion;
    Data.dwPID = 0x999;
    Data.ddrval = NOT_HANDLED;
    if (!NtGdiD3dContextCreate(hdd, hColor, hDepth, &Data))
        Data.ddrval = NOT_HANDLED;
    if (phr)
        *phr = Data.ddrval;
    return Data.ddrval == DD_OK ? Data.dwhContext : 0;
}

static ULONG_PTR CreateContext(HANDLE hdd, HANDLE hColor, HANDLE hDepth, HRESULT *phr)
{
    return CreateContextVersion(hdd, hColor, hDepth, 5, phr);
}

static HRESULT DestroyContext(ULONG_PTR h)
{
    D3DNTHAL_CONTEXTDESTROYDATA Data = { h, NOT_HANDLED };

    return NtGdiD3dContextDestroy(&Data) == DDHAL_DRIVER_HANDLED ? Data.ddrval : NOT_HANDLED;
}

static HRESULT Draw(ULONG_PTR hContext, HANDLE hCmd, HANDLE hVtx, D3DNTHAL_DRAWPRIMITIVES2DATA *p)
{
    p->dwhContext = hContext;
    return NtGdiD3dDrawPrimitives2(hCmd, hVtx, p, NULL, NULL, NULL, NULL) == DDHAL_DRIVER_HANDLED ? p->ddrval : NOT_HANDLED;
}

static VOID Lose(VOID)
{
    EngAcquireSemaphore(Pdev.hsemDevLock);
    DDRAW_vLoseSurfaces(&Pdev);
    EngReleaseSemaphore(Pdev.hsemDevLock);
}

static VOID TestOffer(VOID)
{
    static const LONG aMissing[] = { 0, NoCallbacks, NoGlobalData, NoDraw, NoSurfaceEx, NoDestroy };
    D3DNTHAL_CALLBACKS Callbacks;
    D3DNTHAL_GLOBALDRIVERDATA Global;
    DD_D3DBUFCALLBACKS Buffers;
    DDSURFACEDESC aFormats[3];
    DD_HALINFO Hal;
    DWORD Flags[3], cHeaps, c4;
    HANDLE hdd;
    ULONG n;

    for (n = 0; n < RTL_NUMBER_OF(aMissing); n++)
    {
        hdd = Start(aMissing[n]);
        memset(&Global, 0xcc, sizeof(Global));
        memset(&Callbacks, 0xcc, sizeof(Callbacks));
        HOST_CHECK(NtGdiDdQueryDirectDrawObject(hdd, &Hal, Flags, &Callbacks, &Global, &Buffers, aFormats, &cHeaps, NULL, &c4, NULL));
        HOST_CHECK_MSG(!(Hal.ddCaps.dwCaps & DDCAPS_3D) == (n != 0) && (Global.dwSize == 0) == (n != 0) && (Callbacks.dwSize == 0) == (n != 0),
                       "3D is offered only by a complete driver (%d)", aMissing[n]);
        if (n == 0)
        {
            HOST_CHECK_MSG(Global.dwNumTextureFormats == 3 && aFormats[2].ddpfPixelFormat.dwFourCC == FOURCC_DXT1 &&
                           (Global.hwCaps.dwDevCaps & D3DDEVCAPS_DRAWPRIMITIVES2), "the texture formats are returned");
            HOST_CHECK_MSG(Global.lpTextureFormats == NULL && Callbacks.ContextCreate == NULL && Callbacks.ContextDestroy == NULL &&
                           Hal.lpD3DGlobalDriverData == NULL && Hal.lpD3DHALCallbacks == NULL && Buffers.dwSize == 0,
                           "no kernel address is returned");
        }
        else
        {
            HOST_CHECK_MSG(!Create(hdd, TEXTURE | DDSCAPS_SYSTEMMEMORY, 64, 64, 1) && hrCreate == DDERR_UNSUPPORTED,
                           "without 3D system memory stays in user mode");
        }
        Finish("offers");
    }

    hdd = Start(WithBuffers);
    HOST_CHECK(NtGdiDdQueryDirectDrawObject(hdd, &Hal, Flags, NULL, NULL, &Buffers, NULL, &cHeaps, NULL, &c4, NULL));
    HOST_CHECK_MSG(Buffers.dwSize && Buffers.dwFlags && !Buffers.CreateD3DBuffer && !Buffers.LockD3DBuffer, "buffer callbacks are flags only");
    Finish("buffer offers");
}

static HRESULT Ask(HANDLE hdd, const GUID *pguid, PVOID pv, DWORD cj, DWORD *pcj)
{
    DD_GETDRIVERINFODATA Info = { 0 };

    Info.guidInfo = *pguid;
    Info.lpvData = pv;
    Info.dwExpectedSize = cj;
    NtGdiDdGetDriverInfo(hdd, &Info);
    if (pcj)
        *pcj = Info.dwActualSize;
    return Info.ddRVal;
}

static VOID TestInfo(VOID)
{
    HANDLE hdd = Start(0);
    D3DNTHAL_CALLBACKS3 cb3;
    DD_MISCELLANEOUS2CALLBACKS Misc;
    D3DNTHAL_D3DEXTENDEDCAPS Caps;
    struct { DWORD c; DDPIXELFORMAT pf[4]; } z;
    DWORD adw[400], cj;
    D3DNTHAL_DP2COMMAND aCommand[8] = { { 0 } };
    PVOID pvNext;

    memset(&cb3, 0xcc, sizeof(cb3));
    memset(&Misc, 0xcc, sizeof(Misc));
    HOST_CHECK_MSG(Ask(hdd, &GUID_D3DCallbacks3, &cb3, sizeof(cb3), NULL) == DD_OK && (cb3.dwFlags & D3DNTHAL3_CB32_DRAWPRIMITIVES2) &&
                   !cb3.DrawPrimitives2 && !cb3.ValidateTextureStageState, "the 3D callbacks are flags only");
    HOST_CHECK_MSG(Ask(hdd, &GUID_Miscellaneous2Callbacks, &Misc, sizeof(Misc), NULL) == DD_OK &&
                   Misc.dwFlags == DDHAL_MISC2CB32_CREATESURFACEEX && !Misc.CreateSurfaceEx && !Misc.DestroyDDLocal,
                   "only CreateSurfaceEx is offered");
    HOST_CHECK_MSG(Ask(hdd, &GUID_D3DExtendedCaps, &Caps, sizeof(Caps), NULL) == DD_OK && Caps.dwMaxTextureWidth == 2048, "extended caps");
    HOST_CHECK_MSG(Ask(hdd, &GUID_ZPixelFormats, &z, sizeof(z), &cj) == DD_OK && z.c == 2 && z.pf[1].dwZBufferBitDepth == 24 &&
                   cj == sizeof(DWORD) + 2 * sizeof(DDPIXELFORMAT), "depth formats");

    memset(adw, 0, sizeof(adw));
    adw[1] = 0xffffffff;
    adw[2] = 0x10;
    adw[3] = 304;
    HOST_CHECK_MSG(Ask(hdd, &GUID_DDStereoMode, adw, 304, &cj) == DD_OK && cj == 304 && Drv.dwQueryType == 0x10 && Drv.cbQuery == 304 &&
                   adw[75] == 0x5a5a5a5a && adw[76] == 0, "the driver answers a version 2 query");
    Drv.dwQueryType = 0;
    memset(adw, 0, sizeof(adw));
    HOST_CHECK_MSG(Ask(hdd, &GUID_DDStereoMode, adw, 20, NULL) != DD_OK, "a stereo mode query is refused");
    adw[1] = 0xffffffff;
    adw[2] = 0x19;
    adw[3] = 20;
    HOST_CHECK_MSG(Ask(hdd, &GUID_DDStereoMode, adw, 20, NULL) != DD_OK, "an AGP free request is refused");
    adw[2] = 0x10;
    adw[3] = 304;
    HOST_CHECK_MSG(Ask(hdd, &GUID_DDStereoMode, adw, 20, NULL) != DD_OK, "two different sizes are refused");
    adw[3] = 1600;
    HOST_CHECK_MSG(Ask(hdd, &GUID_DDStereoMode, adw, 1600, NULL) != DD_OK, "a size beyond every answer is refused");
    adw[3] = 12;
    HOST_CHECK_MSG(Ask(hdd, &GUID_DDStereoMode, adw, 12, NULL) != DD_OK && Drv.dwQueryType == 0, "a size without header is refused");

    HOST_CHECK_MSG(Drv.pfnParse != NULL, "the driver gets the parser of unknown commands");
    if (Drv.pfnParse)
    {
        aCommand[0].bCommand = D3DNTDP2OP_WINFO;
        aCommand[0].wStateCount = 1;
        HOST_CHECK_MSG(Drv.pfnParse(aCommand, &pvNext) == DD_OK && pvNext == (PBYTE)(aCommand + 1) + sizeof(D3DNTHAL_DP2WINFO), "hints are skipped");
        aCommand[0].bCommand = D3DNTDP2OP_VIEWPORTINFO;
        HOST_CHECK_MSG(Drv.pfnParse(aCommand, &pvNext) == DD_OK && pvNext == (PBYTE)(aCommand + 1) + sizeof(D3DNTHAL_DP2VIEWPORTINFO), "viewports too");
        aCommand[0].bCommand = 200;
        HOST_CHECK_MSG(Drv.pfnParse(aCommand, &pvNext) == D3DNTERR_COMMAND_UNPARSED && pvNext == aCommand, "other commands are not");
    }
    Finish("queries");
}

static VOID TestTextures(VOID)
{
    static const LEVEL aVideo[3] = { { TEXTURE | DDSCAPS_VIDEOMEMORY, 0, 0, 64, 64, 1 },
                                     { TEXTURE | DDSCAPS_VIDEOMEMORY, DDSCAPS2_MIPMAPSUBLEVEL, 0, 32, 32, 2 },
                                     { TEXTURE | DDSCAPS_VIDEOMEMORY, DDSCAPS2_MIPMAPSUBLEVEL, 0, 16, 16, 3 } };
    static const LEVEL aSystem[2] = { { TEXTURE | DDSCAPS_SYSTEMMEMORY, 0, 0, 13, 9, 4 },
                                      { TEXTURE | DDSCAPS_SYSTEMMEMORY, DDSCAPS2_MIPMAPSUBLEVEL, 0, 6, 4, 5 } };
    static const LEVEL Compressed = { TEXTURE | DDSCAPS_SYSTEMMEMORY, 0, 0, 13, 9, 6, FOURCC_DXT1 };
    static const LEVEL Volume = { TEXTURE | DDSCAPS_SYSTEMMEMORY, DDSCAPS2_VOLUME, 4, 16, 8, 6 };
    static const LEVEL Unknown = { TEXTURE | DDSCAPS_SYSTEMMEMORY, 0, 0, 16, 16, 6, 0x12345678 };
    HANDLE hdd = Start(0), ah[3] = { 0 }, as[2] = { 0 }, h, hOther;
    DD_LOCKDATA Lock = { 0 };
    DD_UNLOCKDATA Unlock = { 0 };
    DD_BLTDATA Blt;
    BOOL bNew;
    LONG c;

    HOST_CHECK_MSG(CreateChain(hdd, aVideo, 3, ah) && Drv.cCreate == 1 && Drv.cLastChain == 3, "a mipmap reaches the driver as one chain (%x)", hrCreate);
    HOST_CHECK_MSG(agbl[0].fpVidMem && agbl[1].fpVidMem && agbl[0].fpVidMem != agbl[1].fpVidMem, "its levels do not share memory");
    NtGdiDdAttachSurface(ah[0], ah[1]);
    NtGdiDdAttachSurface(ah[1], ah[2]);
    HOST_CHECK_MSG(NtGdiDdCreateSurfaceEx(hdd, ah[0], 1) == DD_OK && Drv.Registered[1] && Drv.Registered[2] && Drv.Registered[3],
                   "one call registers all levels");
    HOST_CHECK_MSG(!Create(hdd, TEXTURE | DDSCAPS_VIDEOMEMORY, 8, 8, 2) && hrCreate == DDERR_INVALIDPARAMS, "a used surface handle is refused");
    HOST_CHECK_MSG(!Create(hdd, TEXTURE | DDSCAPS_VIDEOMEMORY, 8, 8, 0x10000) && hrCreate == DDERR_INVALIDPARAMS, "a huge surface handle is refused");
    h = Create(hdd, TEXTURE | DDSCAPS_VIDEOMEMORY, 8, 8, 0);
    c = Drv.cRegister;
    HOST_CHECK_MSG(h && NtGdiDdCreateSurfaceEx(hdd, h, 0) == DDERR_INVALIDPARAMS && NtGdiDdCreateSurfaceEx(hdd, h, 3) == DDERR_INVALIDPARAMS &&
                   NtGdiDdCreateSurfaceEx(hdd, h, 0x10000) == DDERR_INVALIDPARAMS && Drv.cRegister == c, "bad handles do not reach the driver");
    HOST_CHECK_MSG(NtGdiDdCreateSurfaceEx(hdd, h, 40) == DD_OK && Drv.Registered[40], "a surface may get its handle later");
    c = Drv.cRegister;
    HOST_CHECK_MSG(NtGdiDdCreateSurfaceEx(hdd, h, 41) == DDERR_INVALIDPARAMS && Drv.cRegister == c, "a registered surface keeps its handle");
    hOther = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    HOST_CHECK_MSG(NtGdiDdCreateSurfaceEx(hOther, h, 40) == DDERR_INVALIDPARAMS, "a surface of another object is refused");
    NtGdiDdDeleteDirectDrawObject(hOther);
    pCurrentProcess = &ProcessB;
    HOST_CHECK_MSG(NtGdiDdCreateSurfaceEx(hdd, h, 40) == DDERR_INVALIDPARAMS && Drv.cRegister == c, "another process is refused");
    pCurrentProcess = &ProcessA;
    NtGdiDdAttachSurface(ah[2], ah[0]);
    HOST_CHECK_MSG(NtGdiDdCreateSurfaceEx(hdd, ah[0], 1) == DDERR_INVALIDPARAMS && Drv.cRegister == c, "an endless mipmap is refused");
    NtGdiDdUnattachSurface(ah[2], ah[0]);
    NtGdiDdDeleteSurfaceObject(ah[0]);
    HOST_CHECK_MSG(!Drv.Registered[1] && Drv.Registered[2] && Drv.cDestroySurface == 1, "the driver forgets a deleted video memory level");
    NtGdiDdDeleteSurfaceObject(ah[1]);
    NtGdiDdDeleteSurfaceObject(ah[2]);

    c = Drv.cCreate;
    HOST_CHECK_MSG(CreateChain(hdd, aSystem, 2, as) && Drv.cCreate == c && cUserBlocks == 1 && cSecured == 1,
                   "a system memory chain is one secured block (%x)", hrCreate);
    HOST_CHECK_MSG(agbl[0].lPitch == 52 && agbl[1].fpVidMem >= agbl[0].fpVidMem + 52 * 9, "its levels follow each other");
    NtGdiDdAttachSurface(as[0], as[1]);
    HOST_CHECK_MSG(NtGdiDdCreateSurfaceEx(hdd, as[0], 4) == DD_OK && Drv.Registered[4] && Drv.Registered[5], "system memory is registered too");
    HOST_CHECK_MSG(NtGdiDdLock(as[1], &Lock, NULL) == DDHAL_DRIVER_HANDLED && Lock.ddRVal == DD_OK &&
                   (FLATPTR)Lock.lpSurfData == agbl[1].fpVidMem && !Drv.cSurfaceLock && NtGdiDdUnlock(as[1], &Unlock) == DDHAL_DRIVER_HANDLED &&
                   Unlock.ddRVal == DD_OK, "system memory is locked without the driver");
    RtlZeroMemory(&Blt, sizeof(Blt));
    Blt.dwFlags = DDBLT_ROP;
    Blt.rSrc.right = Blt.rSrc.bottom = Blt.rDest.right = Blt.rDest.bottom = 4;
    HOST_CHECK_MSG(NtGdiDdBlt(h, as[0], &Blt) == DDHAL_DRIVER_HANDLED && Drv.cBlt == 1, "the driver copies from system memory");
    HOST_CHECK_MSG(NtGdiDdBlt(as[0], h, &Blt) == DDHAL_DRIVER_NOTHANDLED && Drv.cBlt == 1, "but never draws to it");
    NtGdiDdDeleteSurfaceObject(as[0]);
    HOST_CHECK_MSG(!Drv.Registered[4] && Drv.Registered[5] && cUserBlocks == 1, "a level keeps the block");
    NtGdiDdDeleteSurfaceObject(as[1]);
    HOST_CHECK_MSG(!Drv.Registered[5] && cUserBlocks == 0 && cSecured == 0, "the last level frees it");
    as[0] = as[1] = NULL;
    bSecureFails = 1;
    HOST_CHECK_MSG(!CreateChain(hdd, aSystem, 2, as) && hrCreate == DDERR_OUTOFMEMORY && cUserBlocks == 0, "memory that cannot be secured is not used");
    bSecureFails = 0;

    h = Create(hdd, TEXTURE | DDSCAPS_SYSTEMMEMORY, 8, 8, 4);
    NtGdiDdDestroySurface(h, TRUE);
    as[0] = as[1] = h;
    HOST_CHECK_MSG(!CreateChain(hdd, (LEVEL[2]){ { aSystem[0].dwCaps, 0, 0, 13, 9, 4 }, { aSystem[0].dwCaps, 0, 0, 6, 4, 4 } }, 2, as) &&
                   hrCreate == DDERR_INVALIDPARAMS && cUserBlocks == 0, "a chain does not hold one surface twice");
    NtGdiDdDeleteSurfaceObject(h);

    h = NULL;
    HOST_CHECK_MSG(CreateChain(hdd, &Compressed, 1, &h) && agbl[0].lPitch == 4 * 3 * 8, "a compressed texture has a linear size (%d)", agbl[0].lPitch);
    NtGdiDdDeleteSurfaceObject(h);
    h = NULL;
    HOST_CHECK_MSG(CreateChain(hdd, &Volume, 1, &h) && agbl[0].lPitch == 64 && agbl[0].lSlicePitch == 512, "a volume has slices");
    NtGdiDdDeleteSurfaceObject(h);
    h = NULL;
    HOST_CHECK_MSG(!CreateChain(hdd, &Unknown, 1, &h) && hrCreate == DDERR_INVALIDPIXELFORMAT, "an unknown format has no size");
    HOST_CHECK_MSG(!Create(hdd, DDSCAPS_PRIMARYSURFACE | DDSCAPS_SYSTEMMEMORY, 64, 64, 0) && hrCreate == DDERR_INVALIDCAPS &&
                   !Create(hdd, TEXTURE | DDSCAPS_SYSTEMMEMORY | DDSCAPS_VIDEOMEMORY, 64, 64, 0) && hrCreate == DDERR_INVALIDCAPS,
                   "one surface has one kind of memory");
    HOST_CHECK_MSG(!Create(hdd, TEXTURE | DDSCAPS_SYSTEMMEMORY, 32767, 32767, 0) && hrCreate == DDERR_OUTOFMEMORY, "a surface has a largest size");

    h = Create(hdd, TEXTURE | DDSCAPS_SYSTEMMEMORY, 64, 64, 7);
    NtGdiDdCreateSurfaceEx(hdd, h, 7);
    Lose();
    HOST_CHECK_MSG(!Drv.Registered[7] && Drv.cDestroyLocal == 1, "a mode change forgets all surfaces");
    HOST_CHECK_MSG(NtGdiDdCreateSurfaceEx(hdd, h, 7) == DDERR_SURFACELOST, "a lost surface is not registered");
    NtGdiDdReenableDirectDrawObject(hdd, &bNew);
    HOST_CHECK_MSG(CreateChain(hdd, &(LEVEL){ TEXTURE | DDSCAPS_SYSTEMMEMORY, 0, 0, 64, 64, 7 }, 1, &h) && NtGdiDdCreateSurfaceEx(hdd, h, 7) == DD_OK,
                   "a restored surface is registered again");
    Finish("textures");
}

static VOID TestLargestCubeMap(VOID)
{
    HANDLE hdd = Start(0), ah[72] = { NULL };
    LEVEL aLevels[72] = { { 0 } };
    DWORD i;

    for (i = 0; i < RTL_NUMBER_OF(aLevels); i++)
    {
        aLevels[i].dwCaps = TEXTURE | DDSCAPS_VIDEOMEMORY;
        aLevels[i].dwCaps2 = DDSCAPS2_CUBEMAP | (i % 12 ? DDSCAPS2_MIPMAPSUBLEVEL : 0);
        aLevels[i].cx = aLevels[i].cy = 2048 >> (i % 12);
        aLevels[i].dwHandle = i + 1;
    }
    Drv.bPlace = TRUE;
    HOST_CHECK_MSG(CreateChain(hdd, aLevels, RTL_NUMBER_OF(aLevels), ah) && Drv.cLastChain == RTL_NUMBER_OF(aLevels),
                   "six faces of twelve levels are one chain (0x%x)", hrCreate);
    for (i = 1; i < RTL_NUMBER_OF(aLevels) && ah[0] != NULL; i++)
        HOST_CHECK(NtGdiDdAttachSurface(ah[i % 12 ? i - 1 : 0], ah[i]));
    HOST_CHECK_MSG(NtGdiDdCreateSurfaceEx(hdd, ah[0], 1) == DD_OK && Drv.Registered[72] != NULL, "all faces are registered");
    for (i = 0; i < RTL_NUMBER_OF(aLevels); i++)
        NtGdiDdDeleteSurfaceObject(ah[i]);
    Finish("largest cube map");
}

static VOID TestContexts(VOID)
{
    HANDLE hdd = Start(0), hColor, hDepth, hPlain, hOther;
    D3DNTHAL_DRAWPRIMITIVES2DATA Data = { 0 };
    ULONG_PTR hContext, hSecond;
    BOOL bNew;
    HRESULT hr;

    hColor = Create(hdd, TARGET, 64, 64, 1);
    hDepth = Create(hdd, DEPTH, 64, 64, 2);
    hPlain = Create(hdd, DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY, 64, 64, 3);
    HOST_CHECK(hColor && hDepth && hPlain);
    HOST_CHECK_MSG(!CreateContext(hdd, hColor, hDepth, &hr) && !Drv.cContextCreate, "an unregistered target is refused");
    NtGdiDdCreateSurfaceEx(hdd, hColor, 1);
    NtGdiDdCreateSurfaceEx(hdd, hDepth, 2);
    NtGdiDdCreateSurfaceEx(hdd, hPlain, 3);
    HOST_CHECK_MSG(!CreateContext(hdd, hPlain, NULL, &hr) && !CreateContext(hdd, hColor, hPlain, &hr) && !CreateContext(hdd, NULL, hDepth, &hr) &&
                   !CreateContext(hdd, hColor, (HANDLE)0x12345678, &hr) && !Drv.cContextCreate, "surfaces of the wrong kind are refused");
    hContext = CreateContext(hdd, hColor, hDepth, &hr);
    HOST_CHECK_MSG(hContext && hr == DD_OK && Drv.dwVersion == 5 && Drv.dwPID == 100 && hContext != Drv.hContext,
                   "a context belongs to the calling process and hides the handle of the driver");
    pCurrentProcess = &ProcessB;
    HOST_CHECK_MSG(DestroyContext(hContext) == NOT_HANDLED && !CreateContext(hdd, hColor, NULL, NULL) && !Drv.cContextDestroy, "another process has no access");
    pCurrentProcess = &ProcessA;
    hOther = NtGdiDdCreateDirectDrawObject((HDC)&Screen);
    HOST_CHECK_MSG(!CreateContext(hOther, hColor, NULL, NULL), "surfaces belong to their DirectDraw object");
    NtGdiDdDeleteDirectDrawObject(hOther);
    HOST_CHECK_MSG(DestroyContext(hContext) == DD_OK && Drv.cContextDestroy == 1 && DestroyContext(hContext) == NOT_HANDLED, "a context is destroyed once");
    Drv.bOutOfContexts = 1;
    HOST_CHECK_MSG(!CreateContext(hdd, hColor, NULL, &hr) && hr == D3DNTHAL_OUTOFCONTEXTS, "the driver may run out of contexts");
    Drv.bOutOfContexts = 0;
    Drv.bZeroHandle = 1;
    HOST_CHECK_MSG(!CreateContext(hdd, hColor, NULL, &hr) && hr != DD_OK, "a context without handle is refused");
    Drv.bZeroHandle = 0;
    HOST_CHECK_MSG(!NtGdiD3dContextCreate(hdd, hColor, NULL, NULL) && !Drv.cContexts, "a missing structure is refused");

    hContext = CreateContext(hdd, hColor, hDepth, NULL);
    hSecond = CreateContext(hdd, hColor, NULL, NULL);
    HOST_CHECK(hContext && hSecond && Drv.cContexts == 2);
    pCurrentProcess = &ProcessB;
    Lose();
    pCurrentProcess = &ProcessA;
    HOST_CHECK_MSG(Drv.cContexts == 0, "a mode change destroys all contexts");
    HOST_CHECK_MSG(Draw(hContext, NULL, NULL, &Data) == DDERR_SURFACELOST && !Drv.cDraw, "a lost context says so");
    HOST_CHECK_MSG(DestroyContext(hContext) == DD_OK && Drv.cContextDestroy == 3, "and is destroyed without the driver");
    NtGdiDdReenableDirectDrawObject(hdd, &bNew);
    HOST_CHECK_MSG(Draw(hSecond, NULL, NULL, &Data) == DDERR_SURFACELOST, "it stays lost in the new mode");
    CreateChain(hdd, &(LEVEL){ TARGET, 0, 0, 64, 64, 1 }, 1, &hColor);
    NtGdiDdCreateSurfaceEx(hdd, hColor, 1);
    HOST_CHECK_MSG(CreateContext(hdd, hColor, NULL, NULL) != 0, "a new context works again");
    Finish("process exit with contexts");
}

static VOID TestDraw(VOID)
{
    HANDLE hdd = Start(0), hColor, hCmd, hVtx, hTexture;
    DD_SURFACE_GLOBAL gCmd, gVtx;
    D3DNTHAL_DRAWPRIMITIVES2DATA Data;
    D3DNTHAL_VALIDATETEXTURESTAGESTATEDATA Validate = { 0 };
    ULONG_PTR hContext;
    float aflVertices[24];
    DWORD n;

    static const struct { DWORD dwOffset, dwLength, dwVertexOffset, cVertices, cbVertex; } aBad[] =
    {
        { 4097, 0, 0, 0, 32 }, { 0, 4097, 0, 0, 32 }, { 4000, 97, 0, 0, 32 }, { 0xfffffff0, 32, 0, 0, 32 }, { 16, 0xffffffff, 0, 0, 32 },
        { 0, 16, 2049, 0, 32 }, { 0, 16, 0, 65, 32 }, { 0, 16, 32, 64, 32 }, { 0, 16, 0, 0x08000000, 32 }, { 0, 16, 0, 1, 0x80000000 },
        { 0, 16, 0, 0x10000, 0x10000 }, { 0, 16, 0xffffffe0, 1, 32 }
    };

    hColor = Create(hdd, TARGET, 64, 64, 1);
    NtGdiDdCreateSurfaceEx(hdd, hColor, 1);
    hTexture = Create(hdd, TEXTURE | DDSCAPS_SYSTEMMEMORY, 64, 64, 2);
    hContext = CreateContext(hdd, hColor, NULL, NULL);
    hCmd = CreateBuffer(hdd, DDSCAPS_EXECUTEBUFFER | DDSCAPS_SYSTEMMEMORY, DDSCAPS2_COMMANDBUFFER, 4096, &gCmd);
    hVtx = CreateBuffer(hdd, DDSCAPS_EXECUTEBUFFER | DDSCAPS_SYSTEMMEMORY, DDSCAPS2_VERTEXBUFFER, 2048, &gVtx);
    HOST_CHECK_MSG(hContext && hCmd && hVtx && gCmd.fpVidMem && gVtx.fpVidMem, "buffers are system memory of the process");
    if (!hCmd || !hVtx)
    {
        Finish("drawing");
        return;
    }
    memset((PVOID)gCmd.fpVidMem, 0x11, 4096);
    memset((PBYTE)gCmd.fpVidMem + 16, 0x22, 32);
    *(float *)(gVtx.fpVidMem + 64) = 3.5f;
    Drv.pvUserCommands = (PBYTE)gCmd.fpVidMem + 16;

    RtlZeroMemory(&Data, sizeof(Data));
    Data.dwCommandOffset = 16;
    Data.dwCommandLength = 32;
    Data.dwVertexOffset = 64;
    Data.dwVertexLength = 10;
    Data.dwVertexSize = 32;
    Data.dwVertexType = 0x1c4;
    Drv.bOverwrite = TRUE;
    HOST_CHECK_MSG(Draw(hContext, hCmd, hVtx, &Data) == DD_OK && Drv.cDraw == 1 && Drv.cbCommands == 32, "commands reach the driver");
    for (n = 0; n < 32 && Drv.Commands[n] == 0x22; n++)
        ;
    HOST_CHECK_MSG(n == 32, "a program cannot change commands during the call");
    HOST_CHECK_MSG(Drv.bVertexSurface && Drv.cVertices == 10 && Drv.cbVertex == 32 && Drv.flVertex == 3.5f, "vertices are read in place");
    Drv.bOverwrite = FALSE;

    for (n = 0; n < RTL_NUMBER_OF(aBad); n++)
    {
        RtlZeroMemory(&Data, sizeof(Data));
        Data.dwCommandOffset = aBad[n].dwOffset;
        Data.dwCommandLength = aBad[n].dwLength;
        Data.dwVertexOffset = aBad[n].dwVertexOffset;
        Data.dwVertexLength = aBad[n].cVertices;
        Data.dwVertexSize = aBad[n].cbVertex;
        HOST_CHECK_MSG(Draw(hContext, hCmd, hVtx, &Data) == DDERR_INVALIDPARAMS && Drv.cDraw == 1, "range %u is refused", n);
    }
    RtlZeroMemory(&Data, sizeof(Data));
    Data.dwCommandLength = 16;
    Data.dwVertexSize = 32;
    HOST_CHECK_MSG(Draw(hContext, hTexture, NULL, &Data) == DDERR_INVALIDPARAMS, "a texture holds no commands");
    Data.dwVertexSize = 32;
    HOST_CHECK_MSG(Draw(hContext, hCmd, hTexture, &Data) == DDERR_INVALIDPARAMS && Draw(hContext, NULL, NULL, &Data) == DDERR_INVALIDPARAMS &&
                   Drv.cDraw == 1, "nor vertices, and commands are needed");
    HOST_CHECK_MSG(Draw(0, hCmd, NULL, &Data) == NOT_HANDLED && Draw((ULONG_PTR)hdd, hCmd, NULL, &Data) == NOT_HANDLED, "invented contexts are refused");
    pCurrentProcess = &ProcessB;
    HOST_CHECK_MSG(Draw(hContext, hCmd, NULL, &Data) == NOT_HANDLED && Drv.cDraw == 1, "so are those of another process");
    pCurrentProcess = &ProcessA;
    Data.dwVertexSize = 32;
    HOST_CHECK_MSG(Draw(hContext, hCmd, NULL, &Data) == DD_OK && !Drv.bVertexSurface, "commands may have no vertices");
    Data.dwFlags = D3DNTHALDP2_EXECUTEBUFFER;
    HOST_CHECK_MSG(Draw(hContext, hCmd, NULL, &Data) == DDERR_UNSUPPORTED && Drv.cDraw == 2, "execute buffers are refused");

    RtlZeroMemory(&Data, sizeof(Data));
    aflVertices[8] = 7.25f;
    Data.dwFlags = D3DNTHALDP2_USERMEMVERTICES | D3DNTHALDP2_SWAPCOMMANDBUFFER | D3DNTHALDP2_VIDMEMCOMMANDBUF | D3DNTHALDP2_SWAPVERTEXBUFFER;
    Data.dwCommandLength = 16;
    Data.lpVertices = aflVertices;
    Data.dwVertexOffset = 32;
    Data.dwVertexLength = 2;
    Data.dwVertexSize = 32;
    n = cSecured;
    HOST_CHECK_MSG(Draw(hContext, hCmd, NULL, &Data) == DD_OK && Drv.bVertexUser && Drv.flVertex == 7.25f && cSecured == (LONG)n, "vertices may be user memory");
    HOST_CHECK_MSG(Drv.dwFlags == D3DNTHALDP2_USERMEMVERTICES, "flags that need driver buffers are not passed on (%x)", Drv.dwFlags);
    bSecureFails = 1;
    Data.dwVertexSize = 32;
    n = Drv.cDraw;
    HOST_CHECK_MSG(Draw(hContext, hCmd, NULL, &Data) == DDERR_INVALIDPARAMS && Drv.cDraw == (LONG)n, "vertices that cannot be secured are refused");
    bSecureFails = 0;
    Data.dwVertexSize = 32;
    Data.lpVertices = NULL;
    HOST_CHECK_MSG(Draw(hContext, hCmd, NULL, &Data) == DDERR_INVALIDPARAMS && Drv.cDraw == (LONG)n, "so are missing ones");

    RtlZeroMemory(&Data, sizeof(Data));
    Data.dwCommandOffset = 100;
    Data.dwCommandLength = 32;
    Drv.hrDraw = D3DNTERR_COMMAND_UNPARSED;
    Drv.dwErrorOffset = 8;
    HOST_CHECK_MSG(Draw(hContext, hCmd, NULL, &Data) == D3DNTERR_COMMAND_UNPARSED && Data.dwErrorOffset == 108, "an error offset counts from the user buffer");
    Validate.dwhContext = hContext;
    Validate.dwFlags = 5;
    Validate.dwReserved = 5;
    HOST_CHECK_MSG(NtGdiD3dValidateTextureStageState(&Validate) == DDHAL_DRIVER_HANDLED && Validate.ddrval == DD_OK && Validate.dwNumPasses == 2 &&
                   Validate.dwhContext == hContext, "the driver validates texture stages");
    Validate.dwhContext = (ULONG_PTR)hCmd;
    HOST_CHECK_MSG(NtGdiD3dValidateTextureStageState(&Validate) == DDHAL_DRIVER_NOTHANDLED && Drv.cValidate == 1, "for real contexts only");
    HOST_CHECK_MSG(NtGdiDdDestroyD3DBuffer(hCmd) == DDHAL_DRIVER_HANDLED && Draw(hContext, hCmd, NULL, &Data) == DDERR_INVALIDPARAMS, "a destroyed buffer is gone");
    HOST_CHECK_MSG(NtGdiDdDestroyD3DBuffer(hColor) == DDHAL_DRIVER_NOTHANDLED, "a surface is not a buffer");
    Finish("drawing");
}

static DWORD CountBytes(const BYTE *pj, DWORD cb, BYTE j)
{
    DWORD c = 0;

    while (cb-- != 0)
        c += *pj++ == j;
    return c;
}

static VOID TestResponses(VOID)
{
    HANDLE hdd = Start(0), hColor, hCmd, hVtx, hBig;
    D3DNTHAL_DRAWPRIMITIVES2DATA Data = { 0 };
    DD_SURFACE_GLOBAL gCmd, gVtx, gBig;
    ULONG_PTR hContext;
    PBYTE pj;

    hColor = Create(hdd, TARGET, 64, 64, 1);
    NtGdiDdCreateSurfaceEx(hdd, hColor, 1);
    hContext = CreateContext(hdd, hColor, NULL, NULL);
    hCmd = CreateBuffer(hdd, DDSCAPS_EXECUTEBUFFER | DDSCAPS_SYSTEMMEMORY, DDSCAPS2_COMMANDBUFFER, 4096, &gCmd);
    hVtx = CreateBuffer(hdd, DDSCAPS_EXECUTEBUFFER | DDSCAPS_SYSTEMMEMORY, DDSCAPS2_VERTEXBUFFER, 2048, &gVtx);
    HOST_CHECK(hContext && hCmd && hVtx);
    pj = (PBYTE)gCmd.fpVidMem;

    memset(pj, 0x11, 4096);
    Data.dwCommandOffset = 16;
    Data.dwCommandLength = 32;
    Drv.cbResponse = 40;
    HOST_CHECK_MSG(Draw(hContext, hCmd, NULL, &Data) == DD_OK && Data.dwErrorOffset == 40, "the size of a response is returned (%u)", (unsigned int)Data.dwErrorOffset);
    HOST_CHECK_MSG(CountBytes(pj + 16, 40, 0x77) == 40 && CountBytes(pj, 4096, 0x77) == 40, "a response replaces the commands");

    memset(pj, 0x11, 4096);
    Data.dwCommandOffset = 4000;
    Drv.cbResponse = 0xffffffff;
    HOST_CHECK_MSG(Draw(hContext, hCmd, NULL, &Data) == DD_OK && Data.dwErrorOffset == 96, "a response ends with the buffer (%u)", (unsigned int)Data.dwErrorOffset);
    HOST_CHECK_MSG(CountBytes(pj, 4000, 0x11) == 4000 && CountBytes(pj + 4000, 96, 0x77) == 96, "and stays inside it");

    hBig = CreateBuffer(hdd, DDSCAPS_EXECUTEBUFFER | DDSCAPS_SYSTEMMEMORY, DDSCAPS2_COMMANDBUFFER, 0x40000, &gBig);
    memset((PVOID)gBig.fpVidMem, 0x11, 0x40000);
    Data.dwCommandOffset = 0;
    HOST_CHECK_MSG(Draw(hContext, hBig, NULL, &Data) == DD_OK && Data.dwErrorOffset == 0x4000 &&
                   CountBytes((PBYTE)gBig.fpVidMem, 0x40000, 0x77) == 0x4000, "a response ends with the kernel copy (%u)", (unsigned int)Data.dwErrorOffset);
    Drv.pvReadOnly = (PVOID)ALIGN_UP_BY(gBig.fpVidMem, 0x1000);
    Data.dwCommandOffset = (DWORD)((FLATPTR)Drv.pvReadOnly - gBig.fpVidMem);
    HOST_CHECK_MSG(Draw(hContext, hBig, NULL, &Data) == DD_OK && Data.dwErrorOffset == 0, "a response needs writable memory (%u)", (unsigned int)Data.dwErrorOffset);
    mprotect(Drv.pvReadOnly, 0x1000, 3);
    Drv.pvReadOnly = NULL;
    Data.dwCommandOffset = 4000;

    memset(pj, 0x11, 4096);
    Drv.hrDraw = D3DNTERR_COMMAND_UNPARSED;
    HOST_CHECK_MSG(Draw(hContext, hCmd, NULL, &Data) == D3DNTERR_COMMAND_UNPARSED && CountBytes(pj, 4096, 0x11) == 4096, "a failed call has no response");
    Drv.hrDraw = DD_OK;
    HOST_CHECK(DestroyContext(hContext) == DD_OK);

    hContext = CreateContextVersion(hdd, hColor, NULL, 4, NULL);
    Data.dwCommandOffset = 0;
    Drv.cbResponse = 40;
    HOST_CHECK_MSG(hContext && Draw(hContext, hCmd, NULL, &Data) == DD_OK && CountBytes(pj, 4096, 0x11) == 4096, "older contexts have no responses");
    Finish("responses");
}

static VOID TestBuffers(VOID)
{
    HANDLE hdd = Start(WithBuffers), hColor, hCmd, hVtx, h;
    DD_SURFACE_GLOBAL gCmd, gVtx, g;
    D3DNTHAL_DRAWPRIMITIVES2DATA Data = { 0 };
    DD_LOCKDATA Lock = { 0 };
    DD_UNLOCKDATA Unlock = { 0 };
    ULONG_PTR hContext;
    FLATPTR fpVtx = 0;
    DWORD cbVtx = 0;

    HOST_CHECK_MSG(!CreateBuffer(hdd, DDSCAPS_EXECUTEBUFFER, 0, 0, &g) && hrCreate == DDERR_INVALIDPARAMS &&
                   !CreateBuffer(hdd, DDSCAPS_EXECUTEBUFFER, 0, 0x80000000, &g) && hrCreate == DDERR_INVALIDPARAMS &&
                   !CreateBuffer(hdd, DDSCAPS_TEXTURE, 0, 4096, &g) && hrCreate == DDERR_INVALIDCAPS && !Drv.cBufferCreate, "bad buffers are refused");
    hCmd = CreateBuffer(hdd, DDSCAPS_EXECUTEBUFFER, DDSCAPS2_COMMANDBUFFER, 4096, &gCmd);
    HOST_CHECK_MSG(hCmd && !Drv.cBufferCreate, "commands are always system memory");
    HOST_CHECK_MSG(UserZeroBits == 0, "anywhere in a native process");
    bWow64 = TRUE;
    h = CreateBuffer(hdd, DDSCAPS_EXECUTEBUFFER, DDSCAPS2_COMMANDBUFFER, 4096, &g);
    HOST_CHECK_MSG(h && UserZeroBits == 0x7fffffff, "and where a 32-bit process can reach it: %#llx", (ULONGLONG)UserZeroBits);
    NtGdiDdDestroyD3DBuffer(h);
    bWow64 = FALSE;
    h = CreateBuffer(hdd, DDSCAPS_EXECUTEBUFFER, DDSCAPS2_VERTEXBUFFER, 4096, &g);
    HOST_CHECK_MSG(h && Drv.cBufferCreate == 1 && cUserBlocks == 2, "a buffer the driver ignores is system memory");
    NtGdiDdDestroyD3DBuffer(h);
    HOST_CHECK_MSG(!Drv.cBufferDestroy && cUserBlocks == 1, "and not destroyed by it");
    Drv.bPlaceBuffer = 1;
    hVtx = CreateBuffer(hdd, DDSCAPS_EXECUTEBUFFER | DDSCAPS_VIDEOMEMORY, DDSCAPS2_VERTEXBUFFER, 4096, &gVtx);
    HOST_CHECK_MSG(hVtx && Drv.cBufferCreate == 2 && cUserBlocks == 1, "the driver may place a vertex buffer");
    HOST_CHECK_MSG(NtGdiDdLockD3D(hVtx, &Lock) == DDHAL_DRIVER_HANDLED && Lock.ddRVal == DD_OK && Lock.lpSurfData == (PVOID)0x40710000 &&
                   Drv.cBufferLock == 1 && !Drv.cSurfaceLock, "and lock it");
    HOST_CHECK_MSG(NtGdiDdUnlockD3D(hVtx, &Unlock) == DDHAL_DRIVER_HANDLED && Unlock.ddRVal == DD_OK && Drv.cBufferUnlock == 1, "and unlock it");
    Drv.bStillDrawing = 1;
    HOST_CHECK_MSG(NtGdiDdLockD3D(hVtx, &Lock) == DDHAL_DRIVER_HANDLED && Lock.ddRVal == DDERR_WASSTILLDRAWING, "a busy buffer says so");
    Drv.bStillDrawing = 0;
    HOST_CHECK_MSG(NtGdiDdLockD3D(hCmd, &Lock) == DDHAL_DRIVER_HANDLED && Lock.ddRVal == DD_OK && (FLATPTR)Lock.lpSurfData == gCmd.fpVidMem &&
                   Drv.cBufferLock == 2, "system memory needs no driver");
    HOST_CHECK_MSG(NtGdiDdCreateSurfaceEx(hdd, hVtx, 9) == DD_OK && Drv.Registered[9], "a vertex buffer has a surface handle");
    Drv.Registered[9] = NULL;

    hColor = Create(hdd, TARGET, 64, 64, 1);
    NtGdiDdCreateSurfaceEx(hdd, hColor, 1);
    hContext = CreateContext(hdd, hColor, NULL, NULL);
    Data.dwhContext = hContext;
    Data.dwCommandLength = 16;
    Data.dwVertexLength = 2;
    Data.dwVertexSize = 32;
    Data.dwFlags = D3DNTHALDP2_SWAPVERTEXBUFFER | D3DNTHALDP2_SWAPCOMMANDBUFFER;
    HOST_CHECK_MSG(NtGdiD3dDrawPrimitives2(hCmd, hVtx, &Data, NULL, NULL, &fpVtx, &cbVtx) == DDHAL_DRIVER_HANDLED && Data.ddrval == DD_OK &&
                   Drv.dwFlags == D3DNTHALDP2_SWAPVERTEXBUFFER && fpVtx == 0x720000 && cbVtx == 4096, "the driver swaps its own vertex buffer");
    HOST_CHECK_MSG(NtGdiDdDestroyD3DBuffer(hVtx) == DDHAL_DRIVER_HANDLED && Drv.cBufferDestroy == 1, "the driver destroys its buffer");
    Finish("buffers");
}

static VOID TestFailures(VOID)
{
    static const LEVEL aSystem[2] = { { TEXTURE | DDSCAPS_SYSTEMMEMORY, 0, 0, 16, 16, 4 }, { TEXTURE | DDSCAPS_SYSTEMMEMORY, 0, 0, 8, 8, 5 } };
    D3DNTHAL_DRAWPRIMITIVES2DATA Data;
    HANDLE hdd, hColor, hCmd, as[2];
    DD_SURFACE_GLOBAL g;
    ULONG_PTR hContext;
    BOOLEAN bDone = FALSE;
    LONG n;

    for (n = 0; n < 40; n++)
    {
        hdd = Start(0);
        as[0] = as[1] = NULL;
        RtlZeroMemory(&Data, sizeof(Data));
        Data.dwCommandLength = 16;
        HostPoolFailAfter = n;
        hColor = Create(hdd, TARGET, 64, 64, 1);
        NtGdiDdCreateSurfaceEx(hdd, hColor, 1);
        CreateChain(hdd, aSystem, 2, as);
        NtGdiDdAttachSurface(as[0], as[1]);
        NtGdiDdCreateSurfaceEx(hdd, as[0], 4);
        hCmd = CreateBuffer(hdd, DDSCAPS_EXECUTEBUFFER, DDSCAPS2_COMMANDBUFFER, 4096, &g);
        hContext = CreateContext(hdd, hColor, NULL, NULL);
        bDone = Draw(hContext, hCmd, NULL, &Data) == DD_OK && Drv.Registered[4] && Drv.Registered[5];
        HostPoolFailAfter = -1;
        Finish("failed allocations");
    }
    HOST_CHECK_MSG(bDone, "drawing works once no allocation fails");
}

int main(void)
{
    TestOffer();
    TestInfo();
    TestTextures();
    TestLargestCubeMap();
    TestContexts();
    TestDraw();
    TestResponses();
    TestBuffers();
    TestFailures();
    return HOST_CHECK_DONE();
}
