/*
 * PROJECT:     LiberNT Win32k subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drawing that only the display driver may do
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>

#define NDEBUG
#include <debug.h>

VOID
IntEngBeginOffer(_Out_ PDRIVER_OFFER Offer, _In_ HSURF hsurfSource)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

    ASSERT(pti->pDriverOffer == NULL);
    RtlZeroMemory(Offer, sizeof(*Offer));
    Offer->hsurfSource = hsurfSource;
    pti->pDriverOffer = Offer;
}

ULONG
IntEngEndOffer(_In_ PDRIVER_OFFER Offer, _In_ BOOL Drawn)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

    ASSERT(pti->pDriverOffer == Offer);
    pti->pDriverOffer = NULL;
    if (!Drawn || Offer->Refused)
        return DRIVER_STRETCH_REFUSED;
    return Offer->DrawnByCpu ? DRIVER_STRETCH_DRAWN_BY_CPU : DRIVER_STRETCH_DRAWN;
}

PDRIVER_OFFER
IntEngGetOffer(_In_opt_ SURFOBJ *psoSource)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
    PDRIVER_OFFER Offer = pti ? pti->pDriverOffer : NULL;

    return Offer && psoSource && psoSource->hsurf == Offer->hsurfSource ? Offer : NULL;
}

BOOL
IntEngFinishOffer(_Inout_ PDRIVER_OFFER Offer, _In_ BOOL Drawn)
{
    Offer->psoSource = NULL;
    if (!Drawn)
        Offer->Refused = TRUE;
    return !Offer->Refused;
}

VOID
IntEngMakeOffer(
    _Inout_ PDRIVER_OFFER Offer,
    _In_ SURFOBJ *psoSource,
    _In_ const RECTL *prclDest,
    _In_ const RECTL *prclSource)
{
    Offer->rclDest = *prclDest;
    Offer->rclSource = *prclSource;
    Offer->psoSource = psoSource;
}

BOOL
IntEngIsOfferHandedBack(
    _In_opt_ SURFOBJ *psoSource,
    _In_ const RECTL *prclDest,
    _In_ const RECTL *prclSource)
{
    PDRIVER_OFFER Offer = IntEngGetOffer(psoSource);

    if (Offer == NULL || Offer->psoSource != psoSource)
        return FALSE;
    if (Offer->DrawnByCpu ||
        !RtlEqualMemory(&Offer->rclDest, prclDest, sizeof(*prclDest)) ||
        !RtlEqualMemory(&Offer->rclSource, prclSource, sizeof(*prclSource)))
    {
        Offer->DrawnByCpu = TRUE;
        return FALSE;
    }
    Offer->Refused = TRUE;
    return TRUE;
}
