/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device bitmap and driver acceleration level policy
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define ENGP_ACCEL_NO_POINTER_OR_DEVBITMAPS 1
#define ENGP_ACCEL_NO_ADVANCED_DRAWING      2
#define ENGP_ACCEL_NO_DIRECTDRAW            3
#define ENGP_ACCEL_BASIC_ONLY               4
#define ENGP_ACCEL_NONE                     5

#define ENGP_HOOKS_ADVANCED (HOOK_STRETCHBLT | HOOK_FILLPATH | HOOK_GRADIENTFILL | HOOK_LINETO | \
                             HOOK_ALPHABLEND | HOOK_TRANSPARENTBLT)
#define ENGP_HOOKS_BASIC    (HOOK_BITBLT | HOOK_COPYBITS | HOOK_TEXTOUT | HOOK_STROKEPATH | HOOK_SYNCHRONIZE)

typedef enum _ENGP_DEVBITMAP_RESULT
{
    EngpDevBitmapGdiManaged,
    EngpDevBitmapDriverManaged,
    EngpDevBitmapFailed
} ENGP_DEVBITMAP_RESULT;

static inline
FLONG
EngpFilterHooksForAccelLevel(
    _In_ ULONG AccelLevel,
    _In_ FLONG Hooks)
{
    if (AccelLevel >= ENGP_ACCEL_NO_ADVANCED_DRAWING)
        Hooks &= ~ENGP_HOOKS_ADVANCED;
    if (AccelLevel >= ENGP_ACCEL_BASIC_ONLY)
        Hooks &= ENGP_HOOKS_BASIC;
    return Hooks;
}

static inline
BOOLEAN
EngpAccelLevelAllowsDeviceBitmaps(
    _In_ ULONG AccelLevel)
{
    return AccelLevel < ENGP_ACCEL_NO_POINTER_OR_DEVBITMAPS;
}

static inline
BOOLEAN
EngpAccelLevelAllowsDirectDraw(
    _In_ ULONG AccelLevel)
{
    return AccelLevel < ENGP_ACCEL_NO_DIRECTDRAW;
}

static inline
BOOLEAN
EngpAccelLevelAllowsEscape(
    _In_ ULONG AccelLevel)
{
    return AccelLevel < ENGP_ACCEL_BASIC_ONLY;
}

static inline
BOOLEAN
EngpWantsDeviceBitmap(
    _In_ BOOLEAN DisplayDevice,
    _In_ BOOLEAN DriverCreatesBitmaps,
    _In_ ULONG AccelLevel,
    _In_ ULONG RequestedFormat,
    _In_ ULONG DeviceFormat)
{
    return DisplayDevice &&
           DriverCreatesBitmaps &&
           EngpAccelLevelAllowsDeviceBitmaps(AccelLevel) &&
           RequestedFormat == DeviceFormat;
}

static inline
ENGP_DEVBITMAP_RESULT
EngpClassifyDeviceBitmap(
    _In_opt_ HBITMAP hbm)
{
    if (hbm == NULL)
        return EngpDevBitmapGdiManaged;
    if (hbm == (HBITMAP)(ULONG_PTR)DDI_ERROR || hbm == (HBITMAP)(LONG_PTR)-1)
        return EngpDevBitmapFailed;
    return EngpDevBitmapDriverManaged;
}

static inline
BOOLEAN
EngpDeviceBitmapMatches(
    _In_ BOOLEAN AssociatedWithDevice,
    _In_ LONG cx,
    _In_ LONG cy,
    _In_ ULONG iFormat,
    _In_ LONG RequestedCx,
    _In_ LONG RequestedCy,
    _In_ ULONG RequestedFormat)
{
    return AssociatedWithDevice &&
           cx == RequestedCx &&
           cy == RequestedCy &&
           iFormat == RequestedFormat;
}

static inline
BOOLEAN
EngpSurfaceIsDriverBitmap(
    _In_ BOOLEAN DriverCreated,
    _In_ BOOLEAN Redirection,
    _In_ BOOLEAN HasDriverHandle)
{
    return DriverCreated && !Redirection && HasDriverHandle;
}
