/*
 * PROJECT:     LiberNT DirectX video support
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private D3D9 device contract for the DXVA2 video processor
 * COPYRIGHT:   Copyright 2026 Joseph Poma
 */

#pragma once

#include <windef.h>
#include <unknwn.h>
#include <d3d9.h>

#define LIBERNT_D3D9_VIDEO_BLT_GUID_INIT \
    {0x5d6c9f1e, 0x2b47, 0x4c0a, {0x9e, 0x13, 0x74, 0x0b, 0xd2, 0x8a, 0x61, 0xc5}}

typedef struct ILiberNTVideoBlt ILiberNTVideoBlt;

typedef struct ILiberNTVideoBltVtbl
{
    HRESULT (WINAPI *QueryInterface)(ILiberNTVideoBlt *iface, REFIID iid, void **object);
    ULONG (WINAPI *AddRef)(ILiberNTVideoBlt *iface);
    ULONG (WINAPI *Release)(ILiberNTVideoBlt *iface);

    /* StretchRect for a video processor, which may also scale into an offscreen plain surface. */
    HRESULT (WINAPI *Blt)(ILiberNTVideoBlt *iface, IDirect3DSurface9 *source, const RECT *source_rect,
                          IDirect3DSurface9 *target, const RECT *target_rect, D3DTEXTUREFILTERTYPE filter);
} ILiberNTVideoBltVtbl;

struct ILiberNTVideoBlt
{
    const ILiberNTVideoBltVtbl *lpVtbl;
};

#define ILiberNTVideoBlt_Release(iface) \
    ((iface)->lpVtbl->Release((iface)))
#define ILiberNTVideoBlt_Blt(iface, source, source_rect, target, target_rect, filter) \
    ((iface)->lpVtbl->Blt((iface), (source), (source_rect), (target), (target_rect), (filter)))
