/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Direct3D entry points gdi32 offers for an XDDM display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _GDI32_PCH_
#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H
#include <windef.h>
#define RECT RECTL
#define PRECT PRECTL
#define LPRECT LPRECTL
#define LPCRECT LPCRECTL
#define POINT POINTL
#define LPPOINT PPOINTL
#define PPOINT PPOINTL
#include <winbase.h>
#include <objbase.h>
#include <wingdi.h>
#define _ENGINE_EXPORT_
#include <winddi.h>
#include <winternl.h>
#include <prntfont.h>
#include <winddiui.h>
#include <ddrawi.h>
#include <ddrawgdi.h>
#include "subsystems/win/win32k/include/ntgdityp.h"
#include "sdk/include/psdk/ntgdi.h"
#include "subsystems/win/win32k/include/ntgdihdl.h"

static PGDI_SHARED_HANDLE_TABLE GdiSharedHandleTable;

#include "subsystems/win/win32k/gdi/gdi32/misc/gdientry.c"
#include <hostcheck.h>

const GUID GUID_MiscellaneousCallbacks = { 1 }, GUID_Miscellaneous2Callbacks = { 2 }, GUID_NTCallbacks = { 3 };
const GUID GUID_D3DCallbacks2 = { 4 }, GUID_D3DCallbacks3 = { 5 }, GUID_D3DParseUnknownCommandCallback = { 6 };
const GUID GUID_MotionCompCallbacks = { 7 }, GUID_VideoPortCallbacks = { 8 }, GUID_ColorControlCallbacks = { 9 };

static HANDLE hCommands, hVertices;
static LONG cUnlock, cUnlockD3D;

DWORD APIENTRY NtGdiDdGetDriverInfo(HANDLE hdd, PDD_GETDRIVERINFODATA p)
{
    if (IsEqualGUID(&p->guidInfo, &GUID_D3DCallbacks3))
        ((D3DNTHAL_CALLBACKS3 *)p->lpvData)->dwFlags = D3DNTHAL3_CB32_DRAWPRIMITIVES2 | D3DNTHAL3_CB32_VALIDATETEXTURESTAGESTATE;
    else if (IsEqualGUID(&p->guidInfo, &GUID_Miscellaneous2Callbacks))
        ((DD_MISCELLANEOUS2CALLBACKS *)p->lpvData)->dwFlags = DDHAL_MISC2CB32_CREATESURFACEEX;
    else if (IsEqualGUID(&p->guidInfo, &GUID_NTCallbacks))
        ((DD_NTCALLBACKS *)p->lpvData)->dwFlags = DDHAL_NTCB32_SETEXCLUSIVEMODE | DDHAL_NTCB32_FLIPTOGDISURFACE;
    p->dwActualSize = p->dwExpectedSize;
    p->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

BOOL APIENTRY NtGdiDdQueryDirectDrawObject(HANDLE hdd, DD_HALINFO *ph, DWORD *pdw, LPD3DNTHAL_CALLBACKS pc, LPD3DNTHAL_GLOBALDRIVERDATA pg,
                                           PDD_D3DBUFCALLBACKS pb, LPDDSURFACEDESC pf, DWORD *pcHeaps, VIDEOMEMORY *pvm, DWORD *pc4, DWORD *p4)
{
    pc->dwSize = sizeof(*pc);
    pg->dwSize = sizeof(*pg);
    pb->dwSize = sizeof(*pb);
    pb->dwFlags = DDHAL_EXEBUFCB32_CREATEEXEBUF | DDHAL_EXEBUFCB32_LOCKEXEBUF;
    return TRUE;
}

DWORD APIENTRY NtGdiD3dDrawPrimitives2(HANDLE hCmd, HANDLE hVtx, LPD3DNTHAL_DRAWPRIMITIVES2DATA p, FLATPTR *pfpCmd, DWORD *pcbCmd,
                                       FLATPTR *pfpVtx, DWORD *pcbVtx)
{
    hCommands = hCmd;
    hVertices = hVtx;
    if (pfpVtx != NULL)
    {
        *pfpVtx = 0x1000;
        *pcbVtx = 0x2000;
    }
    p->ddrval = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

DWORD APIENTRY NtGdiD3dContextDestroy(LPD3DNTHAL_CONTEXTDESTROYDATA p) { return DDHAL_DRIVER_HANDLED; }
DWORD APIENTRY NtGdiD3dValidateTextureStageState(LPD3DNTHAL_VALIDATETEXTURESTAGESTATEDATA p) { return DDHAL_DRIVER_HANDLED; }
DWORD APIENTRY NtGdiDdUnlock(HANDLE h, PDD_UNLOCKDATA p) { cUnlock++; return DDHAL_DRIVER_HANDLED; }
DWORD APIENTRY NtGdiDdUnlockD3D(HANDLE h, PDD_UNLOCKDATA p) { cUnlockD3D++; return DDHAL_DRIVER_HANDLED; }

static HRESULT Ask(const GUID *pguid, PVOID pv, DWORD cj)
{
    DDHAL_GETDRIVERINFODATA Info = { 0 };

    Info.guidInfo = *pguid;
    Info.lpvData = pv;
    Info.dwExpectedSize = cj;
    HOST_CHECK_MSG(DdGetDriverInfo(&Info) == DDHAL_DRIVER_HANDLED && Info.dwActualSize == cj, "the driver answers with its size");
    return Info.ddRVal;
}

int main(void)
{
    struct { D3DHAL_CALLBACKS cb; DWORD Guard; } Callbacks;
    D3DHAL_GLOBALDRIVERDATA Global;
    DDHAL_DDEXEBUFCALLBACKS Buffers;
    DDRAWI_DIRECTDRAW_GBL Gbl = { 0 };
    DDHALINFO Hal = { 0 };
    D3DHAL_CALLBACKS3 cb3 = { 0 };
    DDHAL_DDMISCELLANEOUS2CALLBACKS Misc = { 0 };
    DD_NTCALLBACKS Nt = { 0 };
    DDRAWI_DDRAWSURFACE_GBL GblCmd = { 0 }, GblVtx = { 0 };
    DDRAWI_DDRAWSURFACE_LCL Cmd = { 0 }, Vtx = { 0 };
    D3DHAL_DRAWPRIMITIVES2DATA Draw = { 0 };
    DDHAL_UNLOCKDATA Unlock = { 0 };

    memset(&Callbacks, 0xcc, sizeof(Callbacks));
    HOST_CHECK(DdQueryDirectDrawObject(&Gbl, &Hal, NULL, NULL, NULL, &Callbacks.cb, &Global, &Buffers, NULL, NULL, NULL));
    HOST_CHECK_MSG(Callbacks.cb.dwSize == sizeof(Callbacks.cb) && Callbacks.cb.ContextCreate && Callbacks.cb.ContextDestroy &&
                   !Callbacks.cb.dwReserved9 && !Callbacks.cb.GetState && Callbacks.Guard == 0xcccccccc, "the context callbacks are offered");
    HOST_CHECK_MSG(Buffers.CreateExecuteBuffer && Buffers.LockExecuteBuffer && !Buffers.UnlockExecuteBuffer, "buffer callbacks follow the flags");

    HOST_CHECK_MSG(Ask(&GUID_D3DCallbacks3, &cb3, sizeof(cb3)) == DD_OK && cb3.dwSize == sizeof(cb3) && cb3.DrawPrimitives2 &&
                   cb3.ValidateTextureStageState && !cb3.Clear2, "drawing is offered");
    HOST_CHECK_MSG(Ask(&GUID_Miscellaneous2Callbacks, &Misc, sizeof(Misc)) == DD_OK && Misc.CreateSurfaceEx && !Misc.GetDriverState,
                   "surface handles are offered");
    HOST_CHECK_MSG(Ask(&GUID_NTCallbacks, &Nt, sizeof(Nt)) == DD_OK && Nt.SetExclusiveMode && Nt.FlipToGDISurface, "so are the NT callbacks");

    Cmd.lpGbl = &GblCmd;
    Vtx.lpGbl = &GblVtx;
    Cmd.hDDSurface = 0x11;
    Vtx.hDDSurface = 0x22;
    Draw.lpDDCommands = &Cmd;
    Draw.lpDDVertex = &Vtx;
    if (cb3.DrawPrimitives2)
    {
        HOST_CHECK_MSG(cb3.DrawPrimitives2(&Draw) == DDHAL_DRIVER_HANDLED && hCommands == (HANDLE)0x11 && hVertices == (HANDLE)0x22 &&
                       GblVtx.fpVidMem == 0x1000 && GblVtx.dwLinearSize == 0x2000, "drawing passes both buffers and updates them");
        Draw.dwFlags = D3DNTHALDP2_USERMEMVERTICES;
        HOST_CHECK_MSG(cb3.DrawPrimitives2(&Draw) == DDHAL_DRIVER_HANDLED && hVertices == NULL, "user vertices are no buffer");
    }
    Unlock.lpDDSurface = &Vtx;
    DdUnlockD3D(&Unlock);
    HOST_CHECK_MSG(cUnlockD3D == 1 && cUnlock == 0, "a buffer is unlocked as a buffer");
    return HOST_CHECK_DONE();
}
