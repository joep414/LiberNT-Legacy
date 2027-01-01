/*
 * PROJECT:     LiberNT WoW64
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DirectDraw and Direct3D system calls of 32-bit programs on XDDM displays
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <string.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winuser.h"
#include "winternl.h"
#include "objbase.h"
#include "initguid.h"
#include "winddi.h"
#include "d3dhal.h"
#include "ddrawint.h"
#include "d3dnthal.h"
#include "../../../sdk/include/ddk/d3dkmthk.h"
#include "prntfont.h"
#include "../../../subsystems/win/win32k/include/ntgdityp.h"
#include "../../../sdk/include/psdk/ntgdi.h"

#include "wow64win_private.h"

typedef struct _DDSURFACEDESC32
{
    DWORD dwSize;
    DWORD dwFlags;
    DWORD dwHeight;
    DWORD dwWidth;
    LONG lPitch;
    DWORD dwBackBufferCount;
    DWORD dwMipMapCount;
    DWORD dwAlphaBitDepth;
    DWORD dwReserved;
    ULONG lpSurface;
    DDCOLORKEY ddckCKDestOverlay;
    DDCOLORKEY ddckCKDestBlt;
    DDCOLORKEY ddckCKSrcOverlay;
    DDCOLORKEY ddckCKSrcBlt;
    DDPIXELFORMAT ddpfPixelFormat;
    DDSCAPS ddsCaps;
} DDSURFACEDESC32;

typedef struct
{
    DWORD dwSize;
    DWORD dwDDFX;
    DWORD dwROP;
    DWORD dwDDROP;
    DWORD dwRotationAngle;
    DWORD dwZBufferOpCode;
    DWORD dwZBufferLow;
    DWORD dwZBufferHigh;
    DWORD dwZBufferBaseDest;
    DWORD dwZDestConstBitDepth;
    DWORD dwZDestConst;
    DWORD dwZSrcConstBitDepth;
    DWORD dwZSrcConst;
    DWORD dwAlphaEdgeBlendBitDepth;
    DWORD dwAlphaEdgeBlend;
    DWORD dwReserved;
    DWORD dwAlphaDestConstBitDepth;
    DWORD dwAlphaDestConst;
    DWORD dwAlphaSrcConstBitDepth;
    DWORD dwAlphaSrcConst;
    DWORD dwFillColor;
    DDCOLORKEY ddckDestColorkey;
    DDCOLORKEY ddckSrcColorkey;
} DDBLTFX32;

typedef struct
{
    DWORD dwSize;
    DWORD dwAlphaEdgeBlendBitDepth;
    DWORD dwAlphaEdgeBlend;
    DWORD dwReserved;
    DWORD dwAlphaDestConstBitDepth;
    DWORD dwAlphaDestConst;
    DWORD dwAlphaSrcConstBitDepth;
    DWORD dwAlphaSrcConst;
    DDCOLORKEY dckDestColorkey;
    DDCOLORKEY dckSrcColorkey;
    DWORD dwDDFX;
    DWORD dwFlags;
} DDOVERLAYFX32;

typedef struct
{
    DWORD dwFlags;
    ULONG fpStart;
    ULONG fpEnd;
    DDSCAPS ddsCaps;
    DDSCAPS ddsCapsAlt;
    ULONG lpHeap;
} VIDEOMEMORY32;

typedef struct
{
    ULONG fpPrimary;
    DWORD dwFlags;
    DWORD dwDisplayWidth;
    DWORD dwDisplayHeight;
    LONG lDisplayPitch;
    DDPIXELFORMAT ddpfDisplay;
    DWORD dwOffscreenAlign;
    DWORD dwOverlayAlign;
    DWORD dwTextureAlign;
    DWORD dwZBufferAlign;
    DWORD dwAlphaAlign;
    ULONG pvPrimary;
} VIDEOMEMORYINFO32;

typedef struct
{
    DWORD dwSize;
    VIDEOMEMORYINFO32 vmiData;
    DDNTCORECAPS ddCaps;
    ULONG GetDriverInfo;
    DWORD dwFlags;
    ULONG lpD3DGlobalDriverData;
    ULONG lpD3DHALCallbacks;
    ULONG lpD3DBufCallbacks;
} DD_HALINFO32;

typedef struct
{
    DWORD dwSize;
    D3DNTHALDEVICEDESC_V1 hwCaps;
    DWORD dwNumVertices;
    DWORD dwNumClipVertices;
    DWORD dwNumTextureFormats;
    ULONG lpTextureFormats;
} D3DNTHAL_GLOBALDRIVERDATA32;

typedef struct
{
    DWORD dwSize;
    ULONG Callbacks[34];
} D3DNTHAL_CALLBACKS32;

typedef struct
{
    DWORD dwSize;
    DWORD dwFlags;
    ULONG Callbacks[5];
} DD_D3DBUFCALLBACKS32;

typedef struct
{
    DWORD dwBlockSizeY;
    DWORD dwUserMemSize;
    ULONG fpVidMem;
    LONG lPitch;
    LONG yHint;
    LONG xHint;
    DWORD wHeight;
    DWORD wWidth;
    ULONG dwReserved1;
    DDPIXELFORMAT ddpfSurface;
    ULONG fpHeapOffset;
    ULONG hCreatorProcess;
} DD_SURFACE_GLOBAL32;

typedef struct
{
    DWORD dwMipMapCount;
    ULONG lpVideoPort;
    DWORD dwOverlayFlags;
    DDSCAPSEX ddsCapsEx;
    DWORD dwSurfaceHandle;
} DD_SURFACE_MORE32;

typedef struct
{
    ULONG lpGbl;
    DWORD dwFlags;
    DDSCAPS ddsCaps;
    ULONG dwReserved1;
    DDCOLORKEY ddckCKSrcBlt;
    DDCOLORKEY ddckCKDestBlt;
    ULONG lpSurfMore;
    ULONG lpAttachList;
    ULONG lpAttachListFrom;
    RECT rcOverlaySrc;
} DD_SURFACE_LOCAL32;

typedef struct
{
    ULONG lpDD;
    ULONG lpDDSurfaceDesc;
    ULONG lplpSList;
    DWORD dwSCnt;
    HRESULT ddRVal;
    ULONG CreateSurface;
} DD_CREATESURFACEDATA32;

typedef struct
{
    ULONG lpDD;
    ULONG lpDDSurfaceDesc;
    DWORD bIsDifferentPixelFormat;
    HRESULT ddRVal;
    ULONG CanCreateSurface;
} DD_CANCREATESURFACEDATA32;

typedef struct
{
    ULONG lpDD;
    ULONG lpDDSurface;
    DWORD bHasRect;
    RECTL rArea;
    ULONG lpSurfData;
    HRESULT ddRVal;
    ULONG Lock;
    DWORD dwFlags;
    ULONG fpProcess;
} DD_LOCKDATA32;

typedef struct
{
    ULONG lpDD;
    ULONG lpDDSurface;
    HRESULT ddRVal;
    ULONG Unlock;
} DD_UNLOCKDATA32;

typedef struct
{
    ULONG lpDD;
    ULONG lpDDDestSurface;
    RECTL rDest;
    ULONG lpDDSrcSurface;
    RECTL rSrc;
    DWORD dwFlags;
    DWORD dwROPFlags;
    DDBLTFX32 bltFX;
    HRESULT ddRVal;
    ULONG Blt;
    BOOL IsClipped;
    RECTL rOrigDest;
    RECTL rOrigSrc;
    DWORD dwRectCnt;
    ULONG prDestRects;
    DWORD dwAFlags;
    DDARGB ddargbScaleFactors;
} DD_BLTDATA32;

typedef struct
{
    ULONG lpDD;
    ULONG lpDDDestSurface;
    RECTL rDest;
    ULONG lpDDSrcSurface;
    RECTL rSrc;
    DWORD dwFlags;
    DDOVERLAYFX32 overlayFX;
    HRESULT ddRVal;
    ULONG UpdateOverlay;
} DD_UPDATEOVERLAYDATA32;

typedef struct
{
    ULONG lpDD;
    ULONG lpDDSrcSurface;
    ULONG lpDDDestSurface;
    LONG lXPos;
    LONG lYPos;
    HRESULT ddRVal;
    ULONG SetOverlayPosition;
} DD_SETOVERLAYPOSITIONDATA32;

typedef struct
{
    ULONG lpDD;
    ULONG lpSurfCurr;
    ULONG lpSurfTarg;
    DWORD dwFlags;
    HRESULT ddRVal;
    ULONG Flip;
    ULONG lpSurfCurrLeft;
    ULONG lpSurfTargLeft;
} DD_FLIPDATA32;

typedef struct
{
    ULONG lpDD;
    ULONG lpDDSurface;
    ULONG lpSurfAttached;
    HRESULT ddRVal;
    ULONG AddAttachedSurface;
} DD_ADDATTACHEDSURFACEDATA32;

typedef struct
{
    ULONG lpDD;
    ULONG lpDDSurface;
    DWORD dwFlags;
    DDCOLORKEY ckNew;
    HRESULT ddRVal;
    ULONG SetColorKey;
} DD_SETCOLORKEYDATA32;

typedef struct
{
    ULONG lpDD;
    ULONG lpDDSurface;
    DWORD dwFlags;
    HRESULT ddRVal;
    ULONG GetStatus;
} DD_GETBLTSTATUSDATA32, DD_GETFLIPSTATUSDATA32;

typedef struct
{
    ULONG lpDD;
    DWORD dwFlags;
    DWORD bIsInVB;
    ULONG hEvent;
    HRESULT ddRVal;
    ULONG WaitForVerticalBlank;
} DD_WAITFORVERTICALBLANKDATA32;

typedef struct
{
    ULONG lpDD;
    DWORD dwScanLine;
    HRESULT ddRVal;
    ULONG GetScanLine;
} DD_GETSCANLINEDATA32;

typedef struct
{
    ULONG lpDD;
    DDSCAPS DDSCaps;
    DWORD dwTotal;
    DWORD dwFree;
    HRESULT ddRVal;
    ULONG GetAvailDriverMemory;
} DD_GETAVAILDRIVERMEMORYDATA32;

typedef struct
{
    ULONG lpDD;
    DWORD dwEnterExcl;
    DWORD dwReserved;
    HRESULT ddRVal;
    ULONG SetExclusiveMode;
} DD_SETEXCLUSIVEMODEDATA32;

typedef struct
{
    ULONG lpDD;
    DWORD dwToGDI;
    DWORD dwReserved;
    HRESULT ddRVal;
    ULONG FlipToGDISurface;
} DD_FLIPTOGDISURFACEDATA32;

typedef struct
{
    ULONG dhpdev;
    DWORD dwSize;
    DWORD dwFlags;
    GUID guidInfo;
    DWORD dwExpectedSize;
    ULONG lpvData;
    DWORD dwActualSize;
    HRESULT ddRVal;
} DD_GETDRIVERINFODATA32;

typedef struct
{
    ULONG lpDDLcl;
    ULONG lpDDSLcl;
    ULONG lpDDSZLcl;
    DWORD dwPID;
    ULONG dwhContext;
    HRESULT ddrval;
} D3DNTHAL_CONTEXTCREATEDATA32;

typedef struct
{
    ULONG dwhContext;
    HRESULT ddrval;
} D3DNTHAL_CONTEXTDESTROYDATA32;

typedef struct
{
    ULONG dwhContext;
    DWORD dwFlags;
    ULONG dwReserved;
    DWORD dwNumPasses;
    HRESULT ddrval;
} D3DNTHAL_VALIDATETEXTURESTAGESTATEDATA32;

typedef struct
{
    ULONG dwhContext;
    DWORD dwFlags;
    DWORD dwVertexType;
    ULONG lpDDCommands;
    DWORD dwCommandOffset;
    DWORD dwCommandLength;
    ULONG lpVertices;
    DWORD dwVertexOffset;
    DWORD dwVertexLength;
    DWORD dwReqVertexBufSize;
    DWORD dwReqCommandBufSize;
    ULONG lpdwRStates;
    union
    {
        DWORD dwVertexSize;
        HRESULT ddrval;
    };
    DWORD dwErrorOffset;
} D3DNTHAL_DRAWPRIMITIVES2DATA32;

C_ASSERT(sizeof(DDSURFACEDESC32) == 108);
C_ASSERT(FIELD_OFFSET(DDSURFACEDESC32, lpSurface) == 36);
C_ASSERT(FIELD_OFFSET(DDSURFACEDESC32, ddckCKDestOverlay) == 40);
C_ASSERT(FIELD_OFFSET(DDSURFACEDESC32, ddsCaps) == 104);
C_ASSERT(sizeof(DDBLTFX32) == 100);
C_ASSERT(FIELD_OFFSET(DDBLTFX32, dwZDestConst) == 40);
C_ASSERT(FIELD_OFFSET(DDBLTFX32, dwZSrcConst) == 48);
C_ASSERT(FIELD_OFFSET(DDBLTFX32, dwAlphaDestConst) == 68);
C_ASSERT(FIELD_OFFSET(DDBLTFX32, dwAlphaSrcConst) == 76);
C_ASSERT(FIELD_OFFSET(DDBLTFX32, dwFillColor) == 80);
C_ASSERT(FIELD_OFFSET(DDBLTFX32, ddckDestColorkey) == 84);
C_ASSERT(sizeof(DDOVERLAYFX32) == 56);
C_ASSERT(FIELD_OFFSET(DDOVERLAYFX32, dwAlphaDestConst) == 20);
C_ASSERT(FIELD_OFFSET(DDOVERLAYFX32, dwAlphaSrcConst) == 28);
C_ASSERT(FIELD_OFFSET(DDOVERLAYFX32, dckDestColorkey) == 32);
C_ASSERT(sizeof(VIDEOMEMORY32) == 24);
C_ASSERT(FIELD_OFFSET(VIDEOMEMORY32, fpStart) == 4);
C_ASSERT(FIELD_OFFSET(VIDEOMEMORY32, fpEnd) == 8);
C_ASSERT(FIELD_OFFSET(VIDEOMEMORY32, ddsCaps) == 12);
C_ASSERT(FIELD_OFFSET(VIDEOMEMORY32, lpHeap) == 20);
C_ASSERT(sizeof(VIDEOMEMORYINFO32) == 76);
C_ASSERT(FIELD_OFFSET(VIDEOMEMORYINFO32, fpPrimary) == 0);
C_ASSERT(FIELD_OFFSET(VIDEOMEMORYINFO32, ddpfDisplay) == 20);
C_ASSERT(FIELD_OFFSET(VIDEOMEMORYINFO32, pvPrimary) == 72);
C_ASSERT(sizeof(DD_HALINFO32) == 416);
C_ASSERT(FIELD_OFFSET(DD_HALINFO32, vmiData) == 4);
C_ASSERT(FIELD_OFFSET(DD_HALINFO32, ddCaps) == 80);
C_ASSERT(FIELD_OFFSET(DD_HALINFO32, GetDriverInfo) == 396);
C_ASSERT(FIELD_OFFSET(DD_HALINFO32, dwFlags) == 400);
C_ASSERT(FIELD_OFFSET(DD_HALINFO32, lpD3DGlobalDriverData) == 404);
C_ASSERT(FIELD_OFFSET(DD_HALINFO32, lpD3DHALCallbacks) == 408);
C_ASSERT(FIELD_OFFSET(DD_HALINFO32, lpD3DBufCallbacks) == 412);
C_ASSERT(sizeof(D3DNTHAL_GLOBALDRIVERDATA32) == 192);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_GLOBALDRIVERDATA32, hwCaps) == 4);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_GLOBALDRIVERDATA32, dwNumVertices) == 176);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_GLOBALDRIVERDATA32, lpTextureFormats) == 188);
C_ASSERT(sizeof(D3DNTHAL_CALLBACKS32) == 140);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_CALLBACKS32, Callbacks) == 4);
C_ASSERT(sizeof(DD_D3DBUFCALLBACKS32) == 28);
C_ASSERT(FIELD_OFFSET(DD_D3DBUFCALLBACKS32, Callbacks) == 8);
C_ASSERT(sizeof(DD_SURFACE_GLOBAL32) == 76);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_GLOBAL32, dwUserMemSize) == 4);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_GLOBAL32, fpVidMem) == 8);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_GLOBAL32, lPitch) == 12);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_GLOBAL32, dwReserved1) == 32);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_GLOBAL32, ddpfSurface) == 36);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_GLOBAL32, fpHeapOffset) == 68);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_GLOBAL32, hCreatorProcess) == 72);
C_ASSERT(sizeof(DD_SURFACE_MORE32) == 28);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_MORE32, lpVideoPort) == 4);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_MORE32, dwOverlayFlags) == 8);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_MORE32, ddsCapsEx) == 12);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_MORE32, dwSurfaceHandle) == 24);
C_ASSERT(sizeof(DD_SURFACE_LOCAL32) == 60);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_LOCAL32, lpGbl) == 0);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_LOCAL32, ddsCaps) == 8);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_LOCAL32, dwReserved1) == 12);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_LOCAL32, ddckCKSrcBlt) == 16);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_LOCAL32, ddckCKDestBlt) == 24);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_LOCAL32, lpSurfMore) == 32);
C_ASSERT(FIELD_OFFSET(DD_SURFACE_LOCAL32, rcOverlaySrc) == 44);
C_ASSERT(sizeof(DD_CREATESURFACEDATA32) == 24);
C_ASSERT(FIELD_OFFSET(DD_CREATESURFACEDATA32, dwSCnt) == 12);
C_ASSERT(FIELD_OFFSET(DD_CREATESURFACEDATA32, ddRVal) == 16);
C_ASSERT(sizeof(DD_CANCREATESURFACEDATA32) == 20);
C_ASSERT(FIELD_OFFSET(DD_CANCREATESURFACEDATA32, lpDDSurfaceDesc) == 4);
C_ASSERT(FIELD_OFFSET(DD_CANCREATESURFACEDATA32, ddRVal) == 12);
C_ASSERT(sizeof(DD_LOCKDATA32) == 48);
C_ASSERT(FIELD_OFFSET(DD_LOCKDATA32, bHasRect) == 8);
C_ASSERT(FIELD_OFFSET(DD_LOCKDATA32, rArea) == 12);
C_ASSERT(FIELD_OFFSET(DD_LOCKDATA32, lpSurfData) == 28);
C_ASSERT(FIELD_OFFSET(DD_LOCKDATA32, ddRVal) == 32);
C_ASSERT(FIELD_OFFSET(DD_LOCKDATA32, dwFlags) == 40);
C_ASSERT(FIELD_OFFSET(DD_LOCKDATA32, fpProcess) == 44);
C_ASSERT(sizeof(DD_UNLOCKDATA32) == 16);
C_ASSERT(FIELD_OFFSET(DD_UNLOCKDATA32, ddRVal) == 8);
C_ASSERT(sizeof(DD_BLTDATA32) == 212);
C_ASSERT(FIELD_OFFSET(DD_BLTDATA32, rDest) == 8);
C_ASSERT(FIELD_OFFSET(DD_BLTDATA32, rSrc) == 28);
C_ASSERT(FIELD_OFFSET(DD_BLTDATA32, dwFlags) == 44);
C_ASSERT(FIELD_OFFSET(DD_BLTDATA32, bltFX) == 52);
C_ASSERT(FIELD_OFFSET(DD_BLTDATA32, ddRVal) == 152);
C_ASSERT(FIELD_OFFSET(DD_BLTDATA32, IsClipped) == 160);
C_ASSERT(FIELD_OFFSET(DD_BLTDATA32, rOrigDest) == 164);
C_ASSERT(FIELD_OFFSET(DD_BLTDATA32, dwRectCnt) == 196);
C_ASSERT(FIELD_OFFSET(DD_BLTDATA32, prDestRects) == 200);
C_ASSERT(FIELD_OFFSET(DD_BLTDATA32, dwAFlags) == 204);
C_ASSERT(FIELD_OFFSET(DD_BLTDATA32, ddargbScaleFactors) == 208);
C_ASSERT(sizeof(DD_UPDATEOVERLAYDATA32) == 112);
C_ASSERT(FIELD_OFFSET(DD_UPDATEOVERLAYDATA32, rDest) == 8);
C_ASSERT(FIELD_OFFSET(DD_UPDATEOVERLAYDATA32, rSrc) == 28);
C_ASSERT(FIELD_OFFSET(DD_UPDATEOVERLAYDATA32, dwFlags) == 44);
C_ASSERT(FIELD_OFFSET(DD_UPDATEOVERLAYDATA32, overlayFX) == 48);
C_ASSERT(FIELD_OFFSET(DD_UPDATEOVERLAYDATA32, ddRVal) == 104);
C_ASSERT(sizeof(DD_SETOVERLAYPOSITIONDATA32) == 28);
C_ASSERT(FIELD_OFFSET(DD_SETOVERLAYPOSITIONDATA32, lXPos) == 12);
C_ASSERT(FIELD_OFFSET(DD_SETOVERLAYPOSITIONDATA32, ddRVal) == 20);
C_ASSERT(sizeof(DD_FLIPDATA32) == 32);
C_ASSERT(FIELD_OFFSET(DD_FLIPDATA32, dwFlags) == 12);
C_ASSERT(FIELD_OFFSET(DD_FLIPDATA32, ddRVal) == 16);
C_ASSERT(sizeof(DD_ADDATTACHEDSURFACEDATA32) == 20);
C_ASSERT(FIELD_OFFSET(DD_ADDATTACHEDSURFACEDATA32, ddRVal) == 12);
C_ASSERT(sizeof(DD_SETCOLORKEYDATA32) == 28);
C_ASSERT(FIELD_OFFSET(DD_SETCOLORKEYDATA32, dwFlags) == 8);
C_ASSERT(FIELD_OFFSET(DD_SETCOLORKEYDATA32, ckNew) == 12);
C_ASSERT(FIELD_OFFSET(DD_SETCOLORKEYDATA32, ddRVal) == 20);
C_ASSERT(sizeof(DD_GETBLTSTATUSDATA32) == 20);
C_ASSERT(FIELD_OFFSET(DD_GETBLTSTATUSDATA32, dwFlags) == 8);
C_ASSERT(FIELD_OFFSET(DD_GETBLTSTATUSDATA32, ddRVal) == 12);
C_ASSERT(sizeof(DD_GETFLIPSTATUSDATA32) == 20);
C_ASSERT(FIELD_OFFSET(DD_GETFLIPSTATUSDATA32, dwFlags) == 8);
C_ASSERT(FIELD_OFFSET(DD_GETFLIPSTATUSDATA32, ddRVal) == 12);
C_ASSERT(sizeof(DD_WAITFORVERTICALBLANKDATA32) == 24);
C_ASSERT(FIELD_OFFSET(DD_WAITFORVERTICALBLANKDATA32, dwFlags) == 4);
C_ASSERT(FIELD_OFFSET(DD_WAITFORVERTICALBLANKDATA32, bIsInVB) == 8);
C_ASSERT(FIELD_OFFSET(DD_WAITFORVERTICALBLANKDATA32, hEvent) == 12);
C_ASSERT(FIELD_OFFSET(DD_WAITFORVERTICALBLANKDATA32, ddRVal) == 16);
C_ASSERT(sizeof(DD_GETSCANLINEDATA32) == 16);
C_ASSERT(FIELD_OFFSET(DD_GETSCANLINEDATA32, dwScanLine) == 4);
C_ASSERT(FIELD_OFFSET(DD_GETSCANLINEDATA32, ddRVal) == 8);
C_ASSERT(sizeof(DD_GETAVAILDRIVERMEMORYDATA32) == 24);
C_ASSERT(FIELD_OFFSET(DD_GETAVAILDRIVERMEMORYDATA32, DDSCaps) == 4);
C_ASSERT(FIELD_OFFSET(DD_GETAVAILDRIVERMEMORYDATA32, dwTotal) == 8);
C_ASSERT(FIELD_OFFSET(DD_GETAVAILDRIVERMEMORYDATA32, dwFree) == 12);
C_ASSERT(FIELD_OFFSET(DD_GETAVAILDRIVERMEMORYDATA32, ddRVal) == 16);
C_ASSERT(sizeof(DD_SETEXCLUSIVEMODEDATA32) == 20);
C_ASSERT(FIELD_OFFSET(DD_SETEXCLUSIVEMODEDATA32, dwEnterExcl) == 4);
C_ASSERT(FIELD_OFFSET(DD_SETEXCLUSIVEMODEDATA32, ddRVal) == 12);
C_ASSERT(sizeof(DD_FLIPTOGDISURFACEDATA32) == 20);
C_ASSERT(FIELD_OFFSET(DD_FLIPTOGDISURFACEDATA32, dwToGDI) == 4);
C_ASSERT(FIELD_OFFSET(DD_FLIPTOGDISURFACEDATA32, ddRVal) == 12);
C_ASSERT(sizeof(DD_GETDRIVERINFODATA32) == 44);
C_ASSERT(FIELD_OFFSET(DD_GETDRIVERINFODATA32, dwSize) == 4);
C_ASSERT(FIELD_OFFSET(DD_GETDRIVERINFODATA32, guidInfo) == 12);
C_ASSERT(FIELD_OFFSET(DD_GETDRIVERINFODATA32, dwExpectedSize) == 28);
C_ASSERT(FIELD_OFFSET(DD_GETDRIVERINFODATA32, lpvData) == 32);
C_ASSERT(FIELD_OFFSET(DD_GETDRIVERINFODATA32, dwActualSize) == 36);
C_ASSERT(FIELD_OFFSET(DD_GETDRIVERINFODATA32, ddRVal) == 40);
C_ASSERT(sizeof(D3DNTHAL_CONTEXTCREATEDATA32) == 24);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_CONTEXTCREATEDATA32, dwPID) == 12);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_CONTEXTCREATEDATA32, dwhContext) == 16);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_CONTEXTCREATEDATA32, ddrval) == 20);
C_ASSERT(sizeof(D3DNTHAL_CONTEXTDESTROYDATA32) == 8);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_CONTEXTDESTROYDATA32, ddrval) == 4);
C_ASSERT(sizeof(D3DNTHAL_CONTEXTDESTROYALLDATA) == 8);
C_ASSERT(sizeof(D3DNTHAL_VALIDATETEXTURESTAGESTATEDATA32) == 20);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_VALIDATETEXTURESTAGESTATEDATA32, dwNumPasses) == 12);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_VALIDATETEXTURESTAGESTATEDATA32, ddrval) == 16);
C_ASSERT(sizeof(D3DNTHAL_DRAWPRIMITIVES2DATA32) == 56);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_DRAWPRIMITIVES2DATA32, dwFlags) == 4);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_DRAWPRIMITIVES2DATA32, lpDDCommands) == 12);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_DRAWPRIMITIVES2DATA32, dwCommandOffset) == 16);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_DRAWPRIMITIVES2DATA32, lpVertices) == 24);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_DRAWPRIMITIVES2DATA32, dwVertexOffset) == 28);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_DRAWPRIMITIVES2DATA32, lpdwRStates) == 44);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_DRAWPRIMITIVES2DATA32, ddrval) == 48);
C_ASSERT(FIELD_OFFSET(D3DNTHAL_DRAWPRIMITIVES2DATA32, dwErrorOffset) == 52);
C_ASSERT(sizeof(DDNTCORECAPS) == 316);
C_ASSERT(sizeof(D3DNTHALDEVICEDESC_V1) == 172);
C_ASSERT(sizeof(DDPIXELFORMAT) == 32);
C_ASSERT(sizeof(DDSCAPSEX) == 12);

static void surface_desc_32to64( DDSURFACEDESC *desc, const DDSURFACEDESC32 *desc32 )
{
    memset( desc, 0, sizeof(*desc) );
    desc->dwSize            = sizeof(*desc);
    desc->dwFlags           = desc32->dwFlags;
    desc->dwHeight          = desc32->dwHeight;
    desc->dwWidth           = desc32->dwWidth;
    desc->lPitch            = desc32->lPitch;
    desc->dwBackBufferCount = desc32->dwBackBufferCount;
    desc->dwMipMapCount     = desc32->dwMipMapCount;
    desc->dwAlphaBitDepth   = desc32->dwAlphaBitDepth;
    desc->dwReserved        = desc32->dwReserved;
    desc->lpSurface         = ULongToPtr( desc32->lpSurface );
    desc->ddckCKDestOverlay = desc32->ddckCKDestOverlay;
    desc->ddckCKDestBlt     = desc32->ddckCKDestBlt;
    desc->ddckCKSrcOverlay  = desc32->ddckCKSrcOverlay;
    desc->ddckCKSrcBlt      = desc32->ddckCKSrcBlt;
    desc->ddpfPixelFormat   = desc32->ddpfPixelFormat;
    desc->ddsCaps           = desc32->ddsCaps;
}

static void surface_desc_64to32( DDSURFACEDESC32 *desc32, const DDSURFACEDESC *desc )
{
    desc32->dwSize            = sizeof(*desc32);
    desc32->dwFlags           = desc->dwFlags;
    desc32->dwHeight          = desc->dwHeight;
    desc32->dwWidth           = desc->dwWidth;
    desc32->lPitch            = desc->lPitch;
    desc32->dwBackBufferCount = desc->dwBackBufferCount;
    desc32->dwMipMapCount     = desc->dwMipMapCount;
    desc32->dwAlphaBitDepth   = desc->dwAlphaBitDepth;
    desc32->dwReserved        = desc->dwReserved;
    desc32->lpSurface         = PtrToUlong( desc->lpSurface );
    desc32->ddckCKDestOverlay = desc->ddckCKDestOverlay;
    desc32->ddckCKDestBlt     = desc->ddckCKDestBlt;
    desc32->ddckCKSrcOverlay  = desc->ddckCKSrcOverlay;
    desc32->ddckCKSrcBlt      = desc->ddckCKSrcBlt;
    desc32->ddpfPixelFormat   = desc->ddpfPixelFormat;
    desc32->ddsCaps           = desc->ddsCaps;
}

static void surface_global_32to64( DD_SURFACE_GLOBAL *global, const DD_SURFACE_GLOBAL32 *global32 )
{
    memset( global, 0, sizeof(*global) );
    global->dwBlockSizeY    = global32->dwBlockSizeY;
    global->dwUserMemSize   = global32->dwUserMemSize;
    global->fpVidMem        = global32->fpVidMem;
    global->lPitch          = global32->lPitch;
    global->yHint           = global32->yHint;
    global->xHint           = global32->xHint;
    global->wHeight         = global32->wHeight;
    global->wWidth          = global32->wWidth;
    global->dwReserved1     = global32->dwReserved1;
    global->ddpfSurface     = global32->ddpfSurface;
    global->fpHeapOffset    = global32->fpHeapOffset;
    global->hCreatorProcess = LongToHandle( global32->hCreatorProcess );
}

static void surface_global_64to32( DD_SURFACE_GLOBAL32 *global32, const DD_SURFACE_GLOBAL *global )
{
    global32->dwBlockSizeY    = global->dwBlockSizeY;
    global32->dwUserMemSize   = global->dwUserMemSize;
    global32->fpVidMem        = global->fpVidMem;
    global32->lPitch          = global->lPitch;
    global32->yHint           = global->yHint;
    global32->xHint           = global->xHint;
    global32->wHeight         = global->wHeight;
    global32->wWidth          = global->wWidth;
    global32->dwReserved1     = global->dwReserved1;
    global32->ddpfSurface     = global->ddpfSurface;
    global32->fpHeapOffset    = global->fpHeapOffset;
    global32->hCreatorProcess = HandleToUlong( global->hCreatorProcess );
}

static void surface_local_32to64( DD_SURFACE_LOCAL *local, const DD_SURFACE_LOCAL32 *local32 )
{
    memset( local, 0, sizeof(*local) );
    local->dwFlags       = local32->dwFlags;
    local->ddsCaps       = local32->ddsCaps;
    local->ddckCKSrcBlt  = local32->ddckCKSrcBlt;
    local->ddckCKDestBlt = local32->ddckCKDestBlt;
    local->rcOverlaySrc  = local32->rcOverlaySrc;
}

static void surface_more_32to64( DD_SURFACE_MORE *more, const DD_SURFACE_MORE32 *more32 )
{
    memset( more, 0, sizeof(*more) );
    more->dwMipMapCount   = more32->dwMipMapCount;
    more->dwOverlayFlags  = more32->dwOverlayFlags;
    more->ddsCapsEx       = more32->ddsCapsEx;
    more->dwSurfaceHandle = more32->dwSurfaceHandle;
}

typedef DWORD (APIENTRY *create_surfaces_func)( HANDLE, HANDLE *, DDSURFACEDESC *, DD_SURFACE_GLOBAL *, DD_SURFACE_LOCAL *,
                                                DD_SURFACE_MORE *, DD_CREATESURFACEDATA *, HANDLE * );

static NTSTATUS create_surfaces( UINT *args, create_surfaces_func create )
{
    HANDLE ddraw = get_handle( &args );
    const ULONG *old32 = get_ptr( &args );
    const DDSURFACEDESC32 *desc32 = get_ptr( &args );
    DD_SURFACE_GLOBAL32 *global32 = get_ptr( &args );
    DD_SURFACE_LOCAL32 *local32 = get_ptr( &args );
    DD_SURFACE_MORE32 *more32 = get_ptr( &args );
    DD_CREATESURFACEDATA32 *data32 = get_ptr( &args );
    ULONG *new32 = get_ptr( &args );

    const SIZE_T entry = sizeof(DD_SURFACE_GLOBAL) + sizeof(DD_SURFACE_LOCAL) + sizeof(DD_SURFACE_MORE) + 2 * sizeof(HANDLE);
    DWORD i, count = data32->dwSCnt, ret;
    DD_CREATESURFACEDATA data = { 0 };
    DD_SURFACE_GLOBAL *global;
    DD_SURFACE_LOCAL *local;
    DD_SURFACE_MORE *more;
    DDSURFACEDESC desc;
    HANDLE *old, *new;

    if (!count || !(global = Wow64AllocateTemp( count * entry ))) return DDHAL_DRIVER_NOTHANDLED;
    local = (DD_SURFACE_LOCAL *)(global + count);
    more = (DD_SURFACE_MORE *)(local + count);
    old = (HANDLE *)(more + count);
    new = old + count;

    surface_desc_32to64( &desc, desc32 );
    for (i = 0; i < count; i++)
    {
        surface_global_32to64( &global[i], &global32[i] );
        surface_local_32to64( &local[i], &local32[i] );
        surface_more_32to64( &more[i], &more32[i] );
        old[i] = LongToHandle( old32[i] );
        new[i] = NULL;
    }
    data.dwSCnt = count;
    data.ddRVal = data32->ddRVal;

    ret = create( ddraw, old, &desc, global, local, more, &data, new );
    data32->ddRVal = data.ddRVal;
    if (ret == DDHAL_DRIVER_HANDLED && data.ddRVal == DD_OK)
    {
        for (i = 0; i < count; i++)
        {
            surface_global_64to32( &global32[i], &global[i] );
            local32[i].ddsCaps = local[i].ddsCaps;
            more32[i].ddsCapsEx = more[i].ddsCapsEx;
            new32[i] = HandleToUlong( new[i] );
        }
    }
    return ret;
}

typedef DWORD (APIENTRY *can_create_func)( HANDLE, DD_CANCREATESURFACEDATA * );

static NTSTATUS can_create_surface( UINT *args, can_create_func can_create )
{
    HANDLE ddraw = get_handle( &args );
    DD_CANCREATESURFACEDATA32 *data32 = get_ptr( &args );

    DD_CANCREATESURFACEDATA data = { 0 };
    DDSURFACEDESC desc;
    DWORD ret;

    surface_desc_32to64( &desc, ULongToPtr( data32->lpDDSurfaceDesc ));
    data.lpDDSurfaceDesc = &desc;
    data.bIsDifferentPixelFormat = data32->bIsDifferentPixelFormat;
    data.ddRVal = data32->ddRVal;
    ret = can_create( ddraw, &data );
    data32->ddRVal = data.ddRVal;
    return ret;
}

static void lock_data_32to64( DD_LOCKDATA *data, const DD_LOCKDATA32 *data32 )
{
    memset( data, 0, sizeof(*data) );
    data->bHasRect   = data32->bHasRect;
    data->rArea      = data32->rArea;
    data->lpSurfData = ULongToPtr( data32->lpSurfData );
    data->ddRVal     = data32->ddRVal;
    data->dwFlags    = data32->dwFlags;
}

static void lock_data_64to32( DD_LOCKDATA32 *data32, const DD_LOCKDATA *data )
{
    data32->lpSurfData = PtrToUlong( data->lpSurfData );
    data32->ddRVal     = data->ddRVal;
}

static BOOL is_callback_table( const GUID *guid )
{
    return IsEqualGUID( guid, &GUID_MiscellaneousCallbacks ) || IsEqualGUID( guid, &GUID_NTCallbacks ) ||
           IsEqualGUID( guid, &GUID_Miscellaneous2Callbacks ) || IsEqualGUID( guid, &GUID_D3DCallbacks3 );
}

NTSTATUS WINAPI wow64_NtGdiDdCreateDirectDrawObject( UINT *args )
{
    HDC hdc = get_handle( &args );

    return HandleToUlong( NtGdiDdCreateDirectDrawObject( hdc ));
}

NTSTATUS WINAPI wow64_NtGdiDdDeleteDirectDrawObject( UINT *args )
{
    HANDLE ddraw = get_handle( &args );

    return NtGdiDdDeleteDirectDrawObject( ddraw );
}

NTSTATUS WINAPI wow64_NtGdiDdReenableDirectDrawObject( UINT *args )
{
    HANDLE ddraw = get_handle( &args );
    BOOL *new_mode = get_ptr( &args );

    return NtGdiDdReenableDirectDrawObject( ddraw, new_mode );
}

NTSTATUS WINAPI wow64_NtGdiDdQueryDirectDrawObject( UINT *args )
{
    HANDLE ddraw = get_handle( &args );
    DD_HALINFO32 *hal32 = get_ptr( &args );
    DWORD *flags = get_ptr( &args );
    D3DNTHAL_CALLBACKS32 *callbacks32 = get_ptr( &args );
    D3DNTHAL_GLOBALDRIVERDATA32 *global32 = get_ptr( &args );
    DD_D3DBUFCALLBACKS32 *buffers32 = get_ptr( &args );
    DDSURFACEDESC32 *formats32 = get_ptr( &args );
    DWORD *heap_count = get_ptr( &args );
    VIDEOMEMORY32 *heaps32 = get_ptr( &args );
    DWORD *fourcc_count = get_ptr( &args );
    DWORD *fourcc = get_ptr( &args );

    DWORD i, format_space = 0, heap_space = 0, unused[3], fourccs;
    D3DNTHAL_GLOBALDRIVERDATA global;
    D3DNTHAL_CALLBACKS callbacks;
    DD_D3DBUFCALLBACKS buffers;
    DDSURFACEDESC *formats = NULL;
    VIDEOMEMORY *heaps = NULL;
    DD_HALINFO hal;

    if (formats32 || heaps32)
    {
        if (!NtGdiDdQueryDirectDrawObject( ddraw, &hal, unused, NULL, &global, NULL, NULL, &heap_space, NULL, &fourccs, NULL ))
            return FALSE;
        if (formats32) format_space = global.dwNumTextureFormats;
        if (!heaps32) heap_space = 0;
        if (format_space || heap_space)
        {
            if (!(formats = Wow64AllocateTemp( format_space * sizeof(*formats) + heap_space * sizeof(*heaps) ))) return FALSE;
            if (heap_space) heaps = (VIDEOMEMORY *)(formats + format_space);
            if (!format_space) formats = NULL;
        }
    }

    if (!NtGdiDdQueryDirectDrawObject( ddraw, &hal, flags, callbacks32 ? &callbacks : NULL, &global, buffers32 ? &buffers : NULL,
                                       formats, heap_count, heaps, fourcc_count, fourcc ))
        return FALSE;

    memset( hal32, 0, sizeof(*hal32) );
    hal32->dwSize = hal.dwSize < sizeof(hal) ? FIELD_OFFSET( DD_HALINFO32, lpD3DGlobalDriverData ) : sizeof(*hal32);
    hal32->vmiData.fpPrimary        = hal.vmiData.fpPrimary;
    hal32->vmiData.dwFlags          = hal.vmiData.dwFlags;
    hal32->vmiData.dwDisplayWidth   = hal.vmiData.dwDisplayWidth;
    hal32->vmiData.dwDisplayHeight  = hal.vmiData.dwDisplayHeight;
    hal32->vmiData.lDisplayPitch    = hal.vmiData.lDisplayPitch;
    hal32->vmiData.ddpfDisplay      = hal.vmiData.ddpfDisplay;
    hal32->vmiData.dwOffscreenAlign = hal.vmiData.dwOffscreenAlign;
    hal32->vmiData.dwOverlayAlign   = hal.vmiData.dwOverlayAlign;
    hal32->vmiData.dwTextureAlign   = hal.vmiData.dwTextureAlign;
    hal32->vmiData.dwZBufferAlign   = hal.vmiData.dwZBufferAlign;
    hal32->vmiData.dwAlphaAlign     = hal.vmiData.dwAlphaAlign;
    hal32->ddCaps  = hal.ddCaps;
    hal32->dwFlags = hal.dwFlags;

    if (callbacks32)
    {
        memset( callbacks32, 0, sizeof(*callbacks32) );
        if (callbacks.dwSize) callbacks32->dwSize = sizeof(*callbacks32);
    }
    if (global32)
    {
        global32->dwSize              = global.dwSize ? sizeof(*global32) : 0;
        global32->hwCaps              = global.hwCaps;
        global32->dwNumVertices       = global.dwNumVertices;
        global32->dwNumClipVertices   = global.dwNumClipVertices;
        global32->dwNumTextureFormats = global.dwNumTextureFormats;
        global32->lpTextureFormats    = 0;
    }
    if (buffers32)
    {
        memset( buffers32, 0, sizeof(*buffers32) );
        if (buffers.dwSize) buffers32->dwSize = sizeof(*buffers32);
        buffers32->dwFlags = buffers.dwFlags;
    }
    for (i = 0; formats && i < min( format_space, global.dwNumTextureFormats ); i++)
        surface_desc_64to32( &formats32[i], &formats[i] );
    for (i = 0; heaps && i < min( heap_space, *heap_count ); i++)
    {
        heaps32[i].dwFlags    = heaps[i].dwFlags;
        heaps32[i].fpStart    = heaps[i].fpStart;
        heaps32[i].fpEnd      = heaps[i].fpEnd;
        heaps32[i].ddsCaps    = heaps[i].ddsCaps;
        heaps32[i].ddsCapsAlt = heaps[i].ddsCapsAlt;
        heaps32[i].lpHeap     = PtrToUlong( heaps[i].lpHeap );
    }
    return TRUE;
}

NTSTATUS WINAPI wow64_NtGdiDdGetDriverInfo( UINT *args )
{
    HANDLE ddraw = get_handle( &args );
    DD_GETDRIVERINFODATA32 *data32 = get_ptr( &args );

    DD_GETDRIVERINFODATA data = { 0 };
    DWORD ret;

    data.dwSize         = sizeof(data);
    data.dwFlags        = data32->dwFlags;
    data.guidInfo       = data32->guidInfo;
    data.dwExpectedSize = data32->dwExpectedSize;
    data.lpvData        = ULongToPtr( data32->lpvData );
    data.dwActualSize   = data32->dwActualSize;
    data.ddRVal         = data32->ddRVal;

    ret = NtGdiDdGetDriverInfo( ddraw, &data );
    if (ret == DDHAL_DRIVER_HANDLED && data.ddRVal == DD_OK && is_callback_table( &data.guidInfo ))
    {
        const DWORD header = FIELD_OFFSET( DD_MISCELLANEOUSCALLBACKS, GetAvailDriverMemory );

        data.dwActualSize = header + (data.dwActualSize - header) / sizeof(void *) * sizeof(ULONG);
        if (data.dwExpectedSize >= sizeof(DWORD)) *(DWORD *)data.lpvData = data.dwActualSize;
    }
    data32->dwActualSize = data.dwActualSize;
    data32->ddRVal = data.ddRVal;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdCreateSurface( UINT *args )
{
    return create_surfaces( args, NtGdiDdCreateSurface );
}

NTSTATUS WINAPI wow64_NtGdiDdCreateD3DBuffer( UINT *args )
{
    return create_surfaces( args, NtGdiDdCreateD3DBuffer );
}

NTSTATUS WINAPI wow64_NtGdiDdCanCreateSurface( UINT *args )
{
    return can_create_surface( args, NtGdiDdCanCreateSurface );
}

NTSTATUS WINAPI wow64_NtGdiDdCanCreateD3DBuffer( UINT *args )
{
    return can_create_surface( args, NtGdiDdCanCreateD3DBuffer );
}

NTSTATUS WINAPI wow64_NtGdiDdCreateSurfaceObject( UINT *args )
{
    HANDLE ddraw = get_handle( &args );
    HANDLE surface = get_handle( &args );
    const DD_SURFACE_LOCAL32 *local32 = get_ptr( &args );
    const DD_SURFACE_MORE32 *more32 = get_ptr( &args );
    const DD_SURFACE_GLOBAL32 *global32 = get_ptr( &args );
    BOOL complete = get_ulong( &args );

    DD_SURFACE_GLOBAL global;
    DD_SURFACE_LOCAL local;
    DD_SURFACE_MORE more;

    surface_local_32to64( &local, local32 );
    surface_more_32to64( &more, more32 );
    surface_global_32to64( &global, global32 );
    return HandleToUlong( NtGdiDdCreateSurfaceObject( ddraw, surface, &local, &more, &global, complete ));
}

NTSTATUS WINAPI wow64_NtGdiDdCreateSurfaceEx( UINT *args )
{
    HANDLE ddraw = get_handle( &args );
    HANDLE surface = get_handle( &args );
    DWORD id = get_ulong( &args );

    return NtGdiDdCreateSurfaceEx( ddraw, surface, id );
}

NTSTATUS WINAPI wow64_NtGdiDdDeleteSurfaceObject( UINT *args )
{
    HANDLE surface = get_handle( &args );

    return NtGdiDdDeleteSurfaceObject( surface );
}

NTSTATUS WINAPI wow64_NtGdiDdDestroySurface( UINT *args )
{
    HANDLE surface = get_handle( &args );
    BOOL real_destroy = get_ulong( &args );

    return NtGdiDdDestroySurface( surface, real_destroy );
}

NTSTATUS WINAPI wow64_NtGdiDdDestroyD3DBuffer( UINT *args )
{
    HANDLE surface = get_handle( &args );

    return NtGdiDdDestroyD3DBuffer( surface );
}

NTSTATUS WINAPI wow64_NtGdiDdAttachSurface( UINT *args )
{
    HANDLE from = get_handle( &args );
    HANDLE to = get_handle( &args );

    return NtGdiDdAttachSurface( from, to );
}

NTSTATUS WINAPI wow64_NtGdiDdUnattachSurface( UINT *args )
{
    HANDLE surface = get_handle( &args );
    HANDLE attached = get_handle( &args );

    return NtGdiDdUnattachSurface( surface, attached );
}

NTSTATUS WINAPI wow64_NtGdiDdAddAttachedSurface( UINT *args )
{
    HANDLE surface = get_handle( &args );
    HANDLE attached = get_handle( &args );
    DD_ADDATTACHEDSURFACEDATA32 *data32 = get_ptr( &args );

    DD_ADDATTACHEDSURFACEDATA data = { 0 };
    DWORD ret;

    data.ddRVal = data32->ddRVal;
    ret = NtGdiDdAddAttachedSurface( surface, attached, &data );
    data32->ddRVal = data.ddRVal;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdLock( UINT *args )
{
    HANDLE surface = get_handle( &args );
    DD_LOCKDATA32 *data32 = get_ptr( &args );
    HDC hdc = get_handle( &args );

    DD_LOCKDATA data;
    DWORD ret;

    lock_data_32to64( &data, data32 );
    ret = NtGdiDdLock( surface, &data, hdc );
    lock_data_64to32( data32, &data );
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdLockD3D( UINT *args )
{
    HANDLE surface = get_handle( &args );
    DD_LOCKDATA32 *data32 = get_ptr( &args );

    DD_LOCKDATA data;
    DWORD ret;

    lock_data_32to64( &data, data32 );
    ret = NtGdiDdLockD3D( surface, &data );
    lock_data_64to32( data32, &data );
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdUnlock( UINT *args )
{
    HANDLE surface = get_handle( &args );
    DD_UNLOCKDATA32 *data32 = get_ptr( &args );

    DD_UNLOCKDATA data = { 0 };
    DWORD ret;

    data.ddRVal = data32->ddRVal;
    ret = NtGdiDdUnlock( surface, &data );
    data32->ddRVal = data.ddRVal;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdUnlockD3D( UINT *args )
{
    HANDLE surface = get_handle( &args );
    DD_UNLOCKDATA32 *data32 = get_ptr( &args );

    DD_UNLOCKDATA data = { 0 };
    DWORD ret;

    data.ddRVal = data32->ddRVal;
    ret = NtGdiDdUnlockD3D( surface, &data );
    data32->ddRVal = data.ddRVal;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdBlt( UINT *args )
{
    HANDLE dst = get_handle( &args );
    HANDLE src = get_handle( &args );
    DD_BLTDATA32 *data32 = get_ptr( &args );

    const DDBLTFX32 *fx32 = &data32->bltFX;
    DD_BLTDATA data = { 0 };
    DDBLTFX *fx = &data.bltFX;
    DWORD ret;

    data.rDest              = data32->rDest;
    data.rSrc               = data32->rSrc;
    data.dwFlags            = data32->dwFlags;
    data.dwROPFlags         = data32->dwROPFlags;
    data.ddRVal             = data32->ddRVal;
    data.IsClipped          = data32->IsClipped;
    data.rOrigDest          = data32->rOrigDest;
    data.rOrigSrc           = data32->rOrigSrc;
    data.dwRectCnt          = data32->dwRectCnt;
    data.prDestRects        = ULongToPtr( data32->prDestRects );
    data.dwAFlags           = data32->dwAFlags;
    data.ddargbScaleFactors = data32->ddargbScaleFactors;

    fx->dwSize                   = sizeof(*fx);
    fx->dwDDFX                   = fx32->dwDDFX;
    fx->dwROP                    = fx32->dwROP;
    fx->dwDDROP                  = fx32->dwDDROP;
    fx->dwRotationAngle          = fx32->dwRotationAngle;
    fx->dwZBufferOpCode          = fx32->dwZBufferOpCode;
    fx->dwZBufferLow             = fx32->dwZBufferLow;
    fx->dwZBufferHigh            = fx32->dwZBufferHigh;
    fx->dwZBufferBaseDest        = fx32->dwZBufferBaseDest;
    fx->dwZDestConstBitDepth     = fx32->dwZDestConstBitDepth;
    fx->dwZDestConst             = fx32->dwZDestConst;
    fx->dwZSrcConstBitDepth      = fx32->dwZSrcConstBitDepth;
    fx->dwZSrcConst              = fx32->dwZSrcConst;
    fx->dwAlphaEdgeBlendBitDepth = fx32->dwAlphaEdgeBlendBitDepth;
    fx->dwAlphaEdgeBlend         = fx32->dwAlphaEdgeBlend;
    fx->dwReserved               = fx32->dwReserved;
    fx->dwAlphaDestConstBitDepth = fx32->dwAlphaDestConstBitDepth;
    fx->dwAlphaDestConst         = fx32->dwAlphaDestConst;
    fx->dwAlphaSrcConstBitDepth  = fx32->dwAlphaSrcConstBitDepth;
    fx->dwAlphaSrcConst          = fx32->dwAlphaSrcConst;
    fx->dwFillColor              = fx32->dwFillColor;
    fx->ddckDestColorkey         = fx32->ddckDestColorkey;
    fx->ddckSrcColorkey          = fx32->ddckSrcColorkey;

    ret = NtGdiDdBlt( dst, src, &data );
    data32->ddRVal = data.ddRVal;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdUpdateOverlay( UINT *args )
{
    HANDLE dst = get_handle( &args );
    HANDLE src = get_handle( &args );
    DD_UPDATEOVERLAYDATA32 *data32 = get_ptr( &args );

    const DDOVERLAYFX32 *fx32 = &data32->overlayFX;
    DD_UPDATEOVERLAYDATA data = { 0 };
    DDOVERLAYFX *fx = &data.overlayFX;
    DWORD ret;

    data.rDest   = data32->rDest;
    data.rSrc    = data32->rSrc;
    data.dwFlags = data32->dwFlags;
    data.ddRVal  = data32->ddRVal;

    fx->dwSize                   = sizeof(*fx);
    fx->dwAlphaEdgeBlendBitDepth = fx32->dwAlphaEdgeBlendBitDepth;
    fx->dwAlphaEdgeBlend         = fx32->dwAlphaEdgeBlend;
    fx->dwReserved               = fx32->dwReserved;
    fx->dwAlphaDestConstBitDepth = fx32->dwAlphaDestConstBitDepth;
    fx->dwAlphaDestConst         = fx32->dwAlphaDestConst;
    fx->dwAlphaSrcConstBitDepth  = fx32->dwAlphaSrcConstBitDepth;
    fx->dwAlphaSrcConst          = fx32->dwAlphaSrcConst;
    fx->dckDestColorkey          = fx32->dckDestColorkey;
    fx->dckSrcColorkey           = fx32->dckSrcColorkey;
    fx->dwDDFX                   = fx32->dwDDFX;
    fx->dwFlags                  = fx32->dwFlags;

    ret = NtGdiDdUpdateOverlay( dst, src, &data );
    data32->ddRVal = data.ddRVal;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdSetOverlayPosition( UINT *args )
{
    HANDLE src = get_handle( &args );
    HANDLE dst = get_handle( &args );
    DD_SETOVERLAYPOSITIONDATA32 *data32 = get_ptr( &args );

    DD_SETOVERLAYPOSITIONDATA data = { 0 };
    DWORD ret;

    data.lXPos  = data32->lXPos;
    data.lYPos  = data32->lYPos;
    data.ddRVal = data32->ddRVal;
    ret = NtGdiDdSetOverlayPosition( src, dst, &data );
    data32->ddRVal = data.ddRVal;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdFlip( UINT *args )
{
    HANDLE current = get_handle( &args );
    HANDLE target = get_handle( &args );
    HANDLE current_left = get_handle( &args );
    HANDLE target_left = get_handle( &args );
    DD_FLIPDATA32 *data32 = get_ptr( &args );

    DD_FLIPDATA data = { 0 };
    DWORD ret;

    data.dwFlags = data32->dwFlags;
    data.ddRVal  = data32->ddRVal;
    ret = NtGdiDdFlip( current, target, current_left, target_left, &data );
    data32->ddRVal = data.ddRVal;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdFlipToGDISurface( UINT *args )
{
    HANDLE ddraw = get_handle( &args );
    DD_FLIPTOGDISURFACEDATA32 *data32 = get_ptr( &args );

    DD_FLIPTOGDISURFACEDATA data = { 0 };
    DWORD ret;

    data.dwToGDI    = data32->dwToGDI;
    data.dwReserved = data32->dwReserved;
    data.ddRVal     = data32->ddRVal;
    ret = NtGdiDdFlipToGDISurface( ddraw, &data );
    data32->ddRVal = data.ddRVal;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdSetColorKey( UINT *args )
{
    HANDLE surface = get_handle( &args );
    DD_SETCOLORKEYDATA32 *data32 = get_ptr( &args );

    DD_SETCOLORKEYDATA data = { 0 };
    DWORD ret;

    data.dwFlags = data32->dwFlags;
    data.ckNew   = data32->ckNew;
    data.ddRVal  = data32->ddRVal;
    ret = NtGdiDdSetColorKey( surface, &data );
    data32->ddRVal = data.ddRVal;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdGetBltStatus( UINT *args )
{
    HANDLE surface = get_handle( &args );
    DD_GETBLTSTATUSDATA32 *data32 = get_ptr( &args );

    DD_GETBLTSTATUSDATA data = { 0 };
    DWORD ret;

    data.dwFlags = data32->dwFlags;
    data.ddRVal  = data32->ddRVal;
    ret = NtGdiDdGetBltStatus( surface, &data );
    data32->ddRVal = data.ddRVal;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdGetFlipStatus( UINT *args )
{
    HANDLE surface = get_handle( &args );
    DD_GETFLIPSTATUSDATA32 *data32 = get_ptr( &args );

    DD_GETFLIPSTATUSDATA data = { 0 };
    DWORD ret;

    data.dwFlags = data32->dwFlags;
    data.ddRVal  = data32->ddRVal;
    ret = NtGdiDdGetFlipStatus( surface, &data );
    data32->ddRVal = data.ddRVal;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdWaitForVerticalBlank( UINT *args )
{
    HANDLE ddraw = get_handle( &args );
    DD_WAITFORVERTICALBLANKDATA32 *data32 = get_ptr( &args );

    DD_WAITFORVERTICALBLANKDATA data = { 0 };
    DWORD ret;

    data.dwFlags = data32->dwFlags;
    data.bIsInVB = data32->bIsInVB;
    data.hEvent  = data32->hEvent;
    data.ddRVal  = data32->ddRVal;
    ret = NtGdiDdWaitForVerticalBlank( ddraw, &data );
    data32->bIsInVB = data.bIsInVB;
    data32->ddRVal  = data.ddRVal;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdGetScanLine( UINT *args )
{
    HANDLE ddraw = get_handle( &args );
    DD_GETSCANLINEDATA32 *data32 = get_ptr( &args );

    DD_GETSCANLINEDATA data = { 0 };
    DWORD ret;

    data.dwScanLine = data32->dwScanLine;
    data.ddRVal     = data32->ddRVal;
    ret = NtGdiDdGetScanLine( ddraw, &data );
    data32->dwScanLine = data.dwScanLine;
    data32->ddRVal     = data.ddRVal;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdGetAvailDriverMemory( UINT *args )
{
    HANDLE ddraw = get_handle( &args );
    DD_GETAVAILDRIVERMEMORYDATA32 *data32 = get_ptr( &args );

    DD_GETAVAILDRIVERMEMORYDATA data = { 0 };
    DWORD ret;

    data.DDSCaps = data32->DDSCaps;
    data.dwTotal = data32->dwTotal;
    data.dwFree  = data32->dwFree;
    data.ddRVal  = data32->ddRVal;
    ret = NtGdiDdGetAvailDriverMemory( ddraw, &data );
    data32->dwTotal = data.dwTotal;
    data32->dwFree  = data.dwFree;
    data32->ddRVal  = data.ddRVal;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdSetExclusiveMode( UINT *args )
{
    HANDLE ddraw = get_handle( &args );
    DD_SETEXCLUSIVEMODEDATA32 *data32 = get_ptr( &args );

    DD_SETEXCLUSIVEMODEDATA data = { 0 };
    DWORD ret;

    data.dwEnterExcl = data32->dwEnterExcl;
    data.dwReserved  = data32->dwReserved;
    data.ddRVal      = data32->ddRVal;
    ret = NtGdiDdSetExclusiveMode( ddraw, &data );
    data32->ddRVal = data.ddRVal;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiDdSetGammaRamp( UINT *args )
{
    HANDLE ddraw = get_handle( &args );
    HDC hdc = get_handle( &args );
    void *ramp = get_ptr( &args );

    return NtGdiDdSetGammaRamp( ddraw, hdc, ramp );
}

NTSTATUS WINAPI wow64_NtGdiDdGetDC( UINT *args )
{
    HANDLE surface = get_handle( &args );
    PALETTEENTRY *palette = get_ptr( &args );

    return HandleToUlong( NtGdiDdGetDC( surface, palette ));
}

NTSTATUS WINAPI wow64_NtGdiDdReleaseDC( UINT *args )
{
    HANDLE surface = get_handle( &args );

    return NtGdiDdReleaseDC( surface );
}

NTSTATUS WINAPI wow64_NtGdiDdResetVisrgn( UINT *args )
{
    HANDLE surface = get_handle( &args );
    HWND hwnd = get_handle( &args );

    return NtGdiDdResetVisrgn( surface, hwnd );
}

NTSTATUS WINAPI wow64_NtGdiDdGetDxHandle( UINT *args )
{
    HANDLE ddraw = get_handle( &args );
    HANDLE surface = get_handle( &args );
    BOOL release = get_ulong( &args );

    return HandleToUlong( NtGdiDdGetDxHandle( ddraw, surface, release ));
}

NTSTATUS WINAPI wow64_NtGdiD3dContextCreate( UINT *args )
{
    HANDLE ddraw = get_handle( &args );
    HANDLE colour = get_handle( &args );
    HANDLE depth = get_handle( &args );
    D3DNTHAL_CONTEXTCREATEDATA32 *data32 = get_ptr( &args );

    D3DNTHAL_CONTEXTCREATEI data = { 0 };
    BOOL ret;

    data.dwPID      = data32->dwPID;
    data.dwhContext = data32->dwhContext;
    data.ddrval     = data32->ddrval;
    ret = NtGdiD3dContextCreate( ddraw, colour, depth, &data );
    data32->dwhContext = data.dwhContext;
    data32->ddrval     = data.ddrval;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiD3dContextDestroy( UINT *args )
{
    D3DNTHAL_CONTEXTDESTROYDATA32 *data32 = get_ptr( &args );

    D3DNTHAL_CONTEXTDESTROYDATA data;
    DWORD ret;

    data.dwhContext = data32->dwhContext;
    data.ddrval     = data32->ddrval;
    ret = NtGdiD3dContextDestroy( &data );
    data32->ddrval = data.ddrval;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiD3dContextDestroyAll( UINT *args )
{
    D3DNTHAL_CONTEXTDESTROYALLDATA *data = get_ptr( &args );

    return NtGdiD3dContextDestroyAll( data );
}

NTSTATUS WINAPI wow64_NtGdiD3dValidateTextureStageState( UINT *args )
{
    D3DNTHAL_VALIDATETEXTURESTAGESTATEDATA32 *data32 = get_ptr( &args );

    D3DNTHAL_VALIDATETEXTURESTAGESTATEDATA data;
    DWORD ret;

    data.dwhContext  = data32->dwhContext;
    data.dwFlags     = data32->dwFlags;
    data.dwReserved  = data32->dwReserved;
    data.dwNumPasses = data32->dwNumPasses;
    data.ddrval      = data32->ddrval;
    ret = NtGdiD3dValidateTextureStageState( &data );
    data32->dwNumPasses = data.dwNumPasses;
    data32->ddrval      = data.ddrval;
    return ret;
}

NTSTATUS WINAPI wow64_NtGdiD3dDrawPrimitives2( UINT *args )
{
    HANDLE commands = get_handle( &args );
    HANDLE vertices = get_handle( &args );
    D3DNTHAL_DRAWPRIMITIVES2DATA32 *data32 = get_ptr( &args );
    ULONG *command_address32 = get_ptr( &args );
    DWORD *command_size = get_ptr( &args );
    ULONG *vertex_address32 = get_ptr( &args );
    DWORD *vertex_size = get_ptr( &args );

    FLATPTR command_address = command_address32 ? *command_address32 : 0;
    FLATPTR vertex_address = vertex_address32 ? *vertex_address32 : 0;
    D3DNTHAL_DRAWPRIMITIVES2DATA data;
    DWORD ret;

    data.dwhContext          = data32->dwhContext;
    data.dwFlags             = data32->dwFlags;
    data.dwVertexType        = data32->dwVertexType;
    data.lpDDCommands        = NULL;
    data.dwCommandOffset     = data32->dwCommandOffset;
    data.dwCommandLength     = data32->dwCommandLength;
    data.lpVertices          = ULongToPtr( data32->lpVertices );
    data.dwVertexOffset      = data32->dwVertexOffset;
    data.dwVertexLength      = data32->dwVertexLength;
    data.dwReqVertexBufSize  = data32->dwReqVertexBufSize;
    data.dwReqCommandBufSize = data32->dwReqCommandBufSize;
    data.lpdwRStates         = ULongToPtr( data32->lpdwRStates );
    data.dwVertexSize        = data32->dwVertexSize;
    data.dwErrorOffset       = data32->dwErrorOffset;

    ret = NtGdiD3dDrawPrimitives2( commands, vertices, &data, command_address32 ? &command_address : NULL, command_size,
                                   vertex_address32 ? &vertex_address : NULL, vertex_size );
    data32->ddrval        = data.ddrval;
    data32->dwErrorOffset = data.dwErrorOffset;
    if (command_address32) *command_address32 = command_address;
    if (vertex_address32) *vertex_address32 = vertex_address;
    return ret;
}
