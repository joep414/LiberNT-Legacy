/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DirectDraw video memory heaps of XDDM display drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <libernt/win32kagp.h>

BOOLEAN
VIDMEM_bInitializeHeap(
    _Inout_ PVIDEOMEMORY pvm,
    _In_ LONG lDisplayPitch);

BOOLEAN
VIDMEM_bInitializeAgpHeap(
    _Inout_ PVIDEOMEMORY pvm,
    _In_ const WIN32K_AGP_SERVICES *pAgp,
    _In_ ULONGLONG cjLimit);

VOID
VIDMEM_vDeleteHeap(
    _Inout_ PVIDEOMEMORY pvm);

FLATPTR
VIDMEM_fpAllocate(
    _Inout_ LPVMEMHEAP pvmh,
    _In_ DWORD cjWidth,
    _In_ DWORD cLines,
    _In_opt_ const SURFACEALIGNMENT *pAlignment,
    _Out_opt_ PLONG plPitch,
    _Out_opt_ PDWORD pcjSize);

VOID
VIDMEM_vQueryUsage(
    _In_ LPVMEMHEAP pvmh,
    _Out_ PDWORD pcjTotal,
    _Out_ PDWORD pcjFree);
