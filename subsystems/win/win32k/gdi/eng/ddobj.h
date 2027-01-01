/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DirectDraw state of XDDM display devices
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "vidmem.h"

typedef struct _ENGDIRECTDRAW
{
    PPDEVOBJ ppdev;
    DD_DIRECTDRAW_GLOBAL ddGlobal;
    DD_HALINFO ddHalInfo;
    DWORD cHeaps;
    PVIDEOMEMORY pvmList;
    DWORD cFourCC;
    PDWORD pdwFourCC;
    ULONG cUsers;
    BOOLEAN bEnabled;
    WIN32K_AGP_SERVICES AgpServices;
    ULONG cAgpHeaps;
    DD_CALLBACKS ddCallbacks;
    DD_SURFACECALLBACKS ddSurfaceCallbacks;
    DD_PALETTECALLBACKS ddPaletteCallbacks;
    DD_MISCELLANEOUSCALLBACKS ddMiscCallbacks;
    DD_NTCALLBACKS ddNtCallbacks;
    BOOLEAN b3d;
    DD_MISCELLANEOUS2CALLBACKS ddMisc2Callbacks;
    DD_D3DBUFCALLBACKS ddBufferCallbacks;
    D3DNTHAL_CALLBACKS d3dCallbacks;
    D3DNTHAL_CALLBACKS3 d3dCallbacks3;
    D3DNTHAL_GLOBALDRIVERDATA d3dGlobal;
    struct _DDSURFOBJ *pVisible;
} ENGDIRECTDRAW, *PENGDIRECTDRAW;

#define DDRAW_HOOKED(Table, Flag, Function) (((Table).dwFlags & (DWORD)(Flag)) != 0 && (Table).Function != NULL)

VOID
DDRAW_vAttachDevice(
    _Inout_ PPDEVOBJ ppdev);

VOID
DDRAW_vDetachDevice(
    _Inout_ PPDEVOBJ ppdev);

VOID
DDRAW_vExchangeDevices(
    _Inout_ PPDEVOBJ ppdev,
    _Inout_ PPDEVOBJ ppdev2);

_Requires_lock_held_(*ppdev->hsemDevLock)
BOOLEAN
DDRAW_bAddUser(
    _Inout_ PPDEVOBJ ppdev);

_Requires_lock_held_(*ppdev->hsemDevLock)
VOID
DDRAW_vRemoveUser(
    _Inout_ PPDEVOBJ ppdev);

BOOLEAN
DDRAW_bAskDriver(
    _Inout_ PENGDIRECTDRAW pdd,
    _In_ const GUID *pguid,
    _Inout_updates_bytes_(cjData) PVOID pvData,
    _In_ DWORD cjData,
    _Out_opt_ PDWORD pcjActual);

BOOLEAN
DDRAW_bQueryInfo(
    _Inout_ PENGDIRECTDRAW pdd,
    _In_ const GUID *pguid,
    _Out_writes_bytes_(cjData) PVOID pvData,
    _In_ DWORD cjData,
    _Out_opt_ PDWORD pcjActual);

_Requires_lock_held_(*ppdev->hsemDevLock)
VOID
DDRAW_vLoseSurfaces(
    _Inout_ PPDEVOBJ ppdev);

VOID
DDRAW_vCleanupProcess(VOID);
