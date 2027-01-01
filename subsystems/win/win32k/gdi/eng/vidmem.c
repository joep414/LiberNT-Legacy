/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DirectDraw video memory heaps of XDDM display drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "vidmem.h"

DBG_DEFAULT_CHANNEL(EngDev);

#define VIDMEM_MIN_ALIGNMENT sizeof(ULONG)
#define VIDMEM_COMMIT_BLOCK  0x10000
#define VIDMEM_COMMIT_PAGES  (VIDMEM_COMMIT_BLOCK / PAGE_SIZE)

typedef struct _ENGVIDMEMHEAP
{
    VMEMHEAP vmh;
    HSEMAPHORE hsem;
    FLATPTR fpStart;
    DWORD cjWidth;
    DWORD cLines;
    DWORD cjUsed;
    const WIN32K_AGP_SERVICES *pAgp;
    FLATPTR fpDriverStart;
    FLATPTR fpDriverEnd;
} ENGVIDMEMHEAP, *PENGVIDMEMHEAP;

static
DWORD
VIDMEM_dwAlignment(
    _In_ DWORD dwAlignment)
{
    ULONGLONG ullAligned = dwAlignment;

    while (ullAligned % VIDMEM_MIN_ALIGNMENT != 0 || ullAligned == 0)
        ullAligned += dwAlignment != 0 ? dwAlignment : VIDMEM_MIN_ALIGNMENT;
    return ullAligned <= MAXULONG ? (DWORD)ullAligned : 0;
}

static
ULONGLONG
VIDMEM_ullAlignUp(
    _In_ ULONGLONG ullValue,
    _In_ DWORD dwAlignment)
{
    ULONGLONG ullRest;

    ASSERT(dwAlignment != 0);
    ullRest = ullValue % dwAlignment;
    return ullRest != 0 ? ullValue + (dwAlignment - ullRest) : ullValue;
}

static
PVOID
VIDMEM_pvAllocNode(
    _In_ SIZE_T cj)
{
    return ExAllocatePoolZero(PagedPool, cj, GDITAG_VIDMEM);
}

static
VOID
VIDMEM_vFreeNode(
    _In_opt_ PVOID pv)
{
    if (pv != NULL)
        ExFreePoolWithTag(pv, GDITAG_VIDMEM);
}

static
VOID
VIDMEM_vInsertLinear(
    _Inout_ PENGVIDMEMHEAP pHeap,
    _Inout_ LPVMEML pNew)
{
    LPVMEML pPrev = NULL, pNext = pHeap->vmh.freeList;

    while (pNext != NULL && pNext->ptr < pNew->ptr)
    {
        pPrev = pNext;
        pNext = pNext->next;
    }

    ASSERT(pPrev == NULL || pNew->ptr - pPrev->ptr >= pPrev->size);
    ASSERT(pNext == NULL || pNext->ptr - pNew->ptr >= pNew->size);

    pNew->next = pNext;
    if (pPrev != NULL)
        pPrev->next = pNew;
    else
        pHeap->vmh.freeList = pNew;

    if (pNext != NULL && pNext->ptr - pNew->ptr == pNew->size)
    {
        pNew->size += pNext->size;
        pNew->next = pNext->next;
        VIDMEM_vFreeNode(pNext);
    }
    if (pPrev != NULL && pNew->ptr - pPrev->ptr == pPrev->size)
    {
        pPrev->size += pNew->size;
        pPrev->next = pNew->next;
        VIDMEM_vFreeNode(pNew);
    }
}

static
FLATPTR
VIDMEM_fpAllocateLinear(
    _Inout_ PENGVIDMEMHEAP pHeap,
    _In_ DWORD cjWidth,
    _In_ DWORD cLines,
    _In_opt_ const SURFACEALIGNMENT *pAlignment,
    _Out_ PLONG plPitch,
    _Out_ PDWORD pcjSize)
{
    LPVMEML pNode, pPrev = NULL, pBest = NULL, pBestPrev = NULL, pUsed, pTail;
    DWORD dwStartAlignment, dwPitchAlignment, cjGap, cjBestGap = 0, cjTail;
    ULONGLONG ullPitch, ullSize, ullStart;

    dwStartAlignment = VIDMEM_dwAlignment(pAlignment != NULL ? pAlignment->Linear.dwStartAlignment : 0);
    dwPitchAlignment = VIDMEM_dwAlignment(pAlignment != NULL ? pAlignment->Linear.dwPitchAlignment : 0);
    if (dwStartAlignment == 0 || dwPitchAlignment == 0)
        return 0;

    ullPitch = VIDMEM_ullAlignUp(cjWidth, dwPitchAlignment);
    if (ullPitch > MAXLONG)
        return 0;
    ullSize = ullPitch * cLines;
    if (ullSize > pHeap->vmh.dwTotalSize)
        return 0;

    for (pNode = pHeap->vmh.freeList; pNode != NULL; pPrev = pNode, pNode = pNode->next)
    {
        ullStart = VIDMEM_ullAlignUp(pNode->ptr, dwStartAlignment);
        if (ullStart == 0)
            ullStart = dwStartAlignment;
        if (ullStart < pNode->ptr || ullStart - pNode->ptr >= pNode->size)
            continue;
        cjGap = (DWORD)(ullStart - pNode->ptr);
        if (pNode->size - cjGap < ullSize)
            continue;
        if (pBest == NULL || pNode->size < pBest->size)
        {
            pBest = pNode;
            pBestPrev = pPrev;
            cjBestGap = cjGap;
        }
    }
    if (pBest == NULL)
        return 0;

    cjTail = pBest->size - cjBestGap - (DWORD)ullSize;
    pUsed = VIDMEM_pvAllocNode(sizeof(*pUsed));
    pTail = cjTail != 0 ? VIDMEM_pvAllocNode(sizeof(*pTail)) : NULL;
    if (pUsed == NULL || (cjTail != 0 && pTail == NULL))
    {
        VIDMEM_vFreeNode(pUsed);
        VIDMEM_vFreeNode(pTail);
        return 0;
    }

    pUsed->ptr = pBest->ptr + cjBestGap;
    pUsed->size = (DWORD)ullSize;
    pUsed->next = pHeap->vmh.allocList;
    pHeap->vmh.allocList = pUsed;

    if (pTail != NULL)
    {
        pTail->ptr = pUsed->ptr + pUsed->size;
        pTail->size = cjTail;
        pTail->next = pBest->next;
        pBest->next = pTail;
    }
    if (cjBestGap != 0)
    {
        pBest->size = cjBestGap;
    }
    else
    {
        if (pBestPrev != NULL)
            pBestPrev->next = pBest->next;
        else
            pHeap->vmh.freeList = pBest->next;
        VIDMEM_vFreeNode(pBest);
    }

    *plPitch = (LONG)ullPitch;
    *pcjSize = pUsed->size;
    return pUsed->ptr;
}

static
VOID
VIDMEM_vLinkRectangle(
    _Inout_ LPVOID *ppvList,
    _Inout_ LPVMEMR pNode)
{
    pNode->prev = NULL;
    pNode->next = *ppvList;
    if (pNode->next != NULL)
        pNode->next->prev = pNode;
    *ppvList = pNode;
}

static
VOID
VIDMEM_vUnlinkRectangle(
    _Inout_ LPVOID *ppvList,
    _Inout_ LPVMEMR pNode)
{
    ASSERT(pNode->prev != NULL || *ppvList == pNode);
    if (pNode->prev != NULL)
        pNode->prev->next = pNode->next;
    else
        *ppvList = pNode->next;
    if (pNode->next != NULL)
        pNode->next->prev = pNode->prev;
    pNode->next = NULL;
    pNode->prev = NULL;
}

static
VOID
VIDMEM_vInsertRectangle(
    _Inout_ PENGVIDMEMHEAP pHeap,
    _Inout_ LPVMEMR pNew)
{
    LPVMEMR pNode = pHeap->vmh.freeList, pNext;

    while (pNode != NULL)
    {
        pNext = pNode->next;
        if (pNode->x == pNew->x && pNode->cx == pNew->cx &&
            (pNode->y + pNode->cy == pNew->y || pNew->y + pNew->cy == pNode->y))
        {
            pNew->y = min(pNew->y, pNode->y);
            pNew->cy += pNode->cy;
        }
        else if (pNode->y == pNew->y && pNode->cy == pNew->cy &&
                 (pNode->x + pNode->cx == pNew->x || pNew->x + pNew->cx == pNode->x))
        {
            pNew->x = min(pNew->x, pNode->x);
            pNew->cx += pNode->cx;
        }
        else
        {
            pNode = pNext;
            continue;
        }
        VIDMEM_vUnlinkRectangle(&pHeap->vmh.freeList, pNode);
        VIDMEM_vFreeNode(pNode);
        pNode = pHeap->vmh.freeList;
    }

    ASSERT(pNew->x + pNew->cx <= pHeap->cjWidth);
    ASSERT(pNew->y + pNew->cy <= pHeap->cLines);
    VIDMEM_vLinkRectangle(&pHeap->vmh.freeList, pNew);
}

static
VOID
VIDMEM_vAddPiece(
    _Inout_ PENGVIDMEMHEAP pHeap,
    _Inout_ LPVMEMR *apSpare,
    _Inout_ PULONG pcSpare,
    _In_ DWORD x,
    _In_ DWORD y,
    _In_ DWORD cx,
    _In_ DWORD cy)
{
    LPVMEMR pNode;

    if (cx == 0 || cy == 0)
        return;

    ASSERT(*pcSpare != 0);
    pNode = apSpare[--*pcSpare];
    apSpare[*pcSpare] = NULL;
    pNode->x = x;
    pNode->y = y;
    pNode->cx = cx;
    pNode->cy = cy;
    VIDMEM_vLinkRectangle(&pHeap->vmh.freeList, pNode);
}

static
FLATPTR
VIDMEM_fpAllocateRectangular(
    _Inout_ PENGVIDMEMHEAP pHeap,
    _In_ DWORD cjWidth,
    _In_ DWORD cLines,
    _In_opt_ const SURFACEALIGNMENT *pAlignment,
    _Out_ PLONG plPitch,
    _Out_ PDWORD pcjSize)
{
    LPVMEMR pNode, pBest = NULL, apSpare[4] = {NULL}, pUsed;
    DWORD dwXAlignment, dwYAlignment, xBest = 0, yBest = 0, xBase;
    DWORD cxLeft, cxRight, cyTop, cyBottom, x, y, cx, cy;
    ULONGLONG ullWidth, ullX, ullY, ullWaste, ullBestWaste = MAXULONGLONG;
    ULONG cSpare = 0, i;

    dwXAlignment = VIDMEM_dwAlignment(pAlignment != NULL ? pAlignment->Rectangular.dwXAlignment : 0);
    dwYAlignment = pAlignment != NULL ? max(pAlignment->Rectangular.dwYAlignment, 1) : 1;
    ullWidth = VIDMEM_ullAlignUp(cjWidth, VIDMEM_MIN_ALIGNMENT);
    if (dwXAlignment == 0 || ullWidth > pHeap->cjWidth || cLines > pHeap->cLines)
        return 0;

    /* Drivers count aligned lines from the start of the heap: one may hold a single surface and start at any line */
    xBase = (DWORD)(pHeap->fpStart % pHeap->vmh.stride);

    for (pNode = pHeap->vmh.freeList; pNode != NULL; pNode = pNode->next)
    {
        ullX = VIDMEM_ullAlignUp((ULONGLONG)xBase + pNode->x, dwXAlignment) - xBase;
        ullY = VIDMEM_ullAlignUp(pNode->y, dwYAlignment);
        if (pHeap->fpStart + ullY * pHeap->vmh.stride + ullX == 0)
            ullY += dwYAlignment;
        if (ullX + ullWidth > (ULONGLONG)pNode->x + pNode->cx ||
            ullY + cLines > (ULONGLONG)pNode->y + pNode->cy)
        {
            continue;
        }
        ullWaste = (ULONGLONG)pNode->cx * pNode->cy - ullWidth * cLines;
        if (pBest == NULL || ullWaste < ullBestWaste)
        {
            pBest = pNode;
            ullBestWaste = ullWaste;
            xBest = (DWORD)ullX;
            yBest = (DWORD)ullY;
        }
    }
    if (pBest == NULL)
        return 0;

    x = pBest->x;
    y = pBest->y;
    cx = pBest->cx;
    cy = pBest->cy;
    cxLeft = xBest - x;
    cxRight = cx - cxLeft - (DWORD)ullWidth;
    cyTop = yBest - y;
    cyBottom = cy - cyTop - cLines;

    for (i = 0; i < (ULONG)(cxLeft != 0) + (cxRight != 0) + (cyTop != 0) + (cyBottom != 0); i++)
    {
        apSpare[i] = VIDMEM_pvAllocNode(sizeof(VMEMR));
        if (apSpare[i] == NULL)
        {
            while (i-- != 0)
                VIDMEM_vFreeNode(apSpare[i]);
            return 0;
        }
        cSpare++;
    }

    pUsed = pBest;
    VIDMEM_vUnlinkRectangle(&pHeap->vmh.freeList, pUsed);
    if ((ULONGLONG)max(cxLeft, cxRight) * cy >= (ULONGLONG)max(cyTop, cyBottom) * cx)
    {
        VIDMEM_vAddPiece(pHeap, apSpare, &cSpare, x, y, cxLeft, cy);
        VIDMEM_vAddPiece(pHeap, apSpare, &cSpare, x + cx - cxRight, y, cxRight, cy);
        VIDMEM_vAddPiece(pHeap, apSpare, &cSpare, xBest, y, (DWORD)ullWidth, cyTop);
        VIDMEM_vAddPiece(pHeap, apSpare, &cSpare, xBest, yBest + cLines, (DWORD)ullWidth, cyBottom);
    }
    else
    {
        VIDMEM_vAddPiece(pHeap, apSpare, &cSpare, x, y, cx, cyTop);
        VIDMEM_vAddPiece(pHeap, apSpare, &cSpare, x, y + cy - cyBottom, cx, cyBottom);
        VIDMEM_vAddPiece(pHeap, apSpare, &cSpare, x, yBest, cxLeft, cLines);
        VIDMEM_vAddPiece(pHeap, apSpare, &cSpare, x + cx - cxRight, yBest, cxRight, cLines);
    }
    ASSERT(cSpare == 0);

    pUsed->x = xBest;
    pUsed->y = yBest;
    pUsed->cx = (DWORD)ullWidth;
    pUsed->cy = cLines;
    pUsed->size = pUsed->cx * pUsed->cy;
    pUsed->ptr = pHeap->fpStart + (FLATPTR)yBest * pHeap->vmh.stride + xBest;
    VIDMEM_vLinkRectangle(&pHeap->vmh.allocList, pUsed);

    *plPitch = (LONG)pHeap->vmh.stride;
    *pcjSize = pUsed->size;
    return pUsed->ptr;
}

static
VOID
VIDMEM_vFreeLinear(
    _Inout_ PENGVIDMEMHEAP pHeap,
    _In_ FLATPTR ptr)
{
    LPVMEML pLinear, pPrev = NULL;

    for (pLinear = pHeap->vmh.allocList; pLinear != NULL && pLinear->ptr != ptr; pLinear = pLinear->next)
        pPrev = pLinear;
    if (pLinear == NULL)
    {
        ERR("The display driver freed unallocated video memory 0x%p\n", (PVOID)ptr);
        return;
    }

    ASSERT(pHeap->cjUsed >= pLinear->size);
    pHeap->cjUsed -= pLinear->size;
    if (pPrev != NULL)
        pPrev->next = pLinear->next;
    else
        pHeap->vmh.allocList = pLinear->next;
    VIDMEM_vInsertLinear(pHeap, pLinear);
}

static
VOID
VIDMEM_vFreeRectangular(
    _Inout_ PENGVIDMEMHEAP pHeap,
    _In_ FLATPTR ptr)
{
    LPVMEMR pRectangle, pNext;

    for (pRectangle = pHeap->vmh.allocList; pRectangle != NULL && pRectangle->ptr != ptr; pRectangle = pRectangle->next)
        ;
    if (pRectangle == NULL)
    {
        ERR("The display driver freed unallocated video memory 0x%p\n", (PVOID)ptr);
        return;
    }

    ASSERT(pHeap->cjUsed >= pRectangle->size);
    pHeap->cjUsed -= pRectangle->size;
    VIDMEM_vUnlinkRectangle(&pHeap->vmh.allocList, pRectangle);
    VIDMEM_vInsertRectangle(pHeap, pRectangle);
    if (pHeap->vmh.allocList != NULL)
        return;

    pRectangle = pHeap->vmh.freeList;
    while ((pNext = pRectangle->next) != NULL)
    {
        VIDMEM_vUnlinkRectangle(&pHeap->vmh.freeList, pNext);
        VIDMEM_vFreeNode(pNext);
    }
    pRectangle->x = 0;
    pRectangle->y = 0;
    pRectangle->cx = pHeap->cjWidth;
    pRectangle->cy = pHeap->cLines;
    ASSERT(pHeap->cjUsed == 0);
}

static
BOOLEAN
VIDMEM_bCommit(
    _Inout_ PENGVIDMEMHEAP pHeap,
    _In_ FLATPTR fp,
    _In_ DWORD cj)
{
    LPVMEMHEAP pvmh = &pHeap->vmh;
    ULONG iBlock, iFirst, iLast, i, cPages;

    ASSERT(pvmh->dwFlags & VMEMHEAP_LINEAR);
    ASSERT(cj != 0);
    ASSERT(pvmh->dwTotalSize % PAGE_SIZE == 0);
    iBlock = (ULONG)(fp - pHeap->fpStart) / VIDMEM_COMMIT_BLOCK;
    iLast = ((ULONG)(fp - pHeap->fpStart) + (cj - 1)) / VIDMEM_COMMIT_BLOCK;
    ASSERT(iLast / 8 < pvmh->dwAgpCommitMaskSize);

    while (iBlock <= iLast)
    {
        if (pvmh->pAgpCommitMask[iBlock / 8] & (1 << (iBlock % 8)))
        {
            iBlock++;
            continue;
        }
        for (iFirst = iBlock; iBlock <= iLast && !(pvmh->pAgpCommitMask[iBlock / 8] & (1 << (iBlock % 8))); iBlock++)
            ;
        cPages = min(iBlock * VIDMEM_COMMIT_PAGES, pvmh->dwTotalSize / PAGE_SIZE) - iFirst * VIDMEM_COMMIT_PAGES;
        if (!pHeap->pAgp->Agp.AgpCommitPhysical(pHeap->pAgp->Context, pvmh->pvPhysRsrv, cPages, iFirst * VIDMEM_COMMIT_PAGES))
        {
            WARN("%lu pages of AGP memory were not committed\n", cPages);
            return FALSE;
        }
        for (i = iFirst; i < iBlock; i++)
            pvmh->pAgpCommitMask[i / 8] |= 1 << (i % 8);
        pvmh->dwCommitedSize += cPages * PAGE_SIZE;
        ASSERT(pvmh->dwCommitedSize <= pvmh->dwTotalSize);
    }
    return TRUE;
}

FLATPTR
VIDMEM_fpAllocate(
    _Inout_ LPVMEMHEAP pvmh,
    _In_ DWORD cjWidth,
    _In_ DWORD cLines,
    _In_opt_ const SURFACEALIGNMENT *pAlignment,
    _Out_opt_ PLONG plPitch,
    _Out_opt_ PDWORD pcjSize)
{
    PENGVIDMEMHEAP pHeap = CONTAINING_RECORD(pvmh, ENGVIDMEMHEAP, vmh);
    FLATPTR fp;
    LONG lPitch = 0;
    DWORD cjSize = 0;

    ASSERT(pvmh != NULL);
    if (cjWidth == 0 || cLines == 0)
        return 0;

    EngAcquireSemaphore(pHeap->hsem);
    if (pvmh->dwFlags & VMEMHEAP_LINEAR)
        fp = VIDMEM_fpAllocateLinear(pHeap, cjWidth, cLines, pAlignment, &lPitch, &cjSize);
    else
        fp = VIDMEM_fpAllocateRectangular(pHeap, cjWidth, cLines, pAlignment, &lPitch, &cjSize);
    if (fp != 0)
    {
        ASSERT(fp >= pHeap->fpStart);
        ASSERT(cjSize <= pvmh->dwTotalSize - pHeap->cjUsed);
        pHeap->cjUsed += cjSize;
        if (pHeap->pAgp != NULL && !VIDMEM_bCommit(pHeap, fp, cjSize))
        {
            VIDMEM_vFreeLinear(pHeap, fp);
            fp = 0;
        }
    }
    EngReleaseSemaphore(pHeap->hsem);

    if (fp != 0 && plPitch != NULL)
        *plPitch = lPitch;
    if (fp != 0 && pcjSize != NULL)
        *pcjSize = cjSize;
    return fp;
}

VOID
VIDMEM_vQueryUsage(
    _In_ LPVMEMHEAP pvmh,
    _Out_ PDWORD pcjTotal,
    _Out_ PDWORD pcjFree)
{
    PENGVIDMEMHEAP pHeap = CONTAINING_RECORD(pvmh, ENGVIDMEMHEAP, vmh);

    ASSERT(pvmh != NULL);
    EngAcquireSemaphore(pHeap->hsem);
    ASSERT(pHeap->cjUsed <= pvmh->dwTotalSize);
    *pcjTotal = pvmh->dwTotalSize;
    *pcjFree = pvmh->dwTotalSize - pHeap->cjUsed;
    EngReleaseSemaphore(pHeap->hsem);
}

static
BOOLEAN
VIDMEM_bCreateHeap(
    _Inout_ PVIDEOMEMORY pvm,
    _In_ DWORD cjSize,
    _In_ DWORD cjStride)
{
    PENGVIDMEMHEAP pHeap;
    LPVMEML pLinear;
    LPVMEMR pRectangle;

    pHeap = ExAllocatePoolZero(PagedPool, sizeof(*pHeap), GDITAG_VIDMEM);
    if (pHeap == NULL)
        return FALSE;
    pHeap->hsem = EngCreateSemaphore();
    if (pHeap->hsem == NULL)
    {
        ExFreePoolWithTag(pHeap, GDITAG_VIDMEM);
        return FALSE;
    }
    pHeap->fpStart = pvm->fpStart;
    pHeap->vmh.dwTotalSize = cjSize;

    if (pvm->dwFlags & VIDMEM_ISRECTANGULAR)
    {
        pHeap->vmh.dwFlags = VMEMHEAP_RECTANGULAR;
        pHeap->vmh.stride = cjStride;
        pHeap->cjWidth = pvm->dwWidth;
        pHeap->cLines = pvm->dwHeight;
        pRectangle = VIDMEM_pvAllocNode(sizeof(*pRectangle));
        if (pRectangle != NULL)
        {
            pRectangle->cx = pHeap->cjWidth;
            pRectangle->cy = pHeap->cLines;
        }
        pHeap->vmh.freeList = pRectangle;
    }
    else
    {
        pHeap->vmh.dwFlags = VMEMHEAP_LINEAR;
        pLinear = VIDMEM_pvAllocNode(sizeof(*pLinear));
        if (pLinear != NULL)
        {
            pLinear->ptr = pvm->fpStart;
            pLinear->size = cjSize;
        }
        pHeap->vmh.freeList = pLinear;
    }
    if (pHeap->vmh.freeList == NULL)
    {
        EngDeleteSemaphore(pHeap->hsem);
        ExFreePoolWithTag(pHeap, GDITAG_VIDMEM);
        return FALSE;
    }

    pvm->lpHeap = &pHeap->vmh;
    pvm->dwFlags &= ~VIDMEM_HEAPDISABLED;
    pvm->dwFlags |= VIDMEM_ISHEAP;
    return TRUE;
}

static
VOID
VIDMEM_vDisableHeap(
    _Inout_ PVIDEOMEMORY pvm)
{
    pvm->dwFlags &= ~VIDMEM_ISHEAP;
    pvm->dwFlags |= VIDMEM_HEAPDISABLED;
    pvm->lpHeap = NULL;
}

BOOLEAN
VIDMEM_bInitializeHeap(
    _Inout_ PVIDEOMEMORY pvm,
    _In_ LONG lDisplayPitch)
{
    ULONGLONG ullSize = 0;
    DWORD cjStride = lDisplayPitch < 0 ? 0 - (DWORD)lDisplayPitch : (DWORD)lDisplayPitch;

    ASSERT(pvm != NULL);
    if (pvm->dwFlags & VIDMEM_ISRECTANGULAR)
    {
        if (pvm->dwWidth <= cjStride &&
            (pvm->dwHeight == 0 ||
             pvm->fpStart + ((ULONGLONG)(pvm->dwHeight - 1) * cjStride + pvm->dwWidth) <= (FLATPTR)-1))
        {
            ullSize = (ULONGLONG)pvm->dwWidth * pvm->dwHeight;
        }
    }
    else if (pvm->fpEnd >= pvm->fpStart)
    {
        ullSize = (ULONGLONG)(pvm->fpEnd - pvm->fpStart) + 1;
    }

    if (!(pvm->dwFlags & (VIDMEM_ISNONLOCAL | VIDMEM_HEAPDISABLED)) && ullSize != 0 && ullSize <= MAXULONG &&
        VIDMEM_bCreateHeap(pvm, (DWORD)ullSize, cjStride))
    {
        return TRUE;
    }
    VIDMEM_vDisableHeap(pvm);
    return FALSE;
}

BOOLEAN
VIDMEM_bInitializeAgpHeap(
    _Inout_ PVIDEOMEMORY pvm,
    _In_ const WIN32K_AGP_SERVICES *pAgp,
    _In_ ULONGLONG cjLimit)
{
    VIDEO_PORT_CACHE_TYPE Caching = (pvm->dwFlags & VIDMEM_ISWC) ? VpWriteCombined : VpNonCached;
    FLATPTR fpDriverStart = pvm->fpStart, fpDriverEnd = pvm->fpEnd;
    ULONGLONG ullSize;
    PHYSICAL_ADDRESS Address;
    PVOID pvReservation = NULL;
    ULONG cPages, cPagesMin, cjMask;
    PENGVIDMEMHEAP pHeap;
    PBYTE pjMask;

    ASSERT(pvm->dwFlags & VIDMEM_ISNONLOCAL);
    ASSERT(!(pvm->dwFlags & VIDMEM_ISHEAP));
    if ((pvm->dwFlags & VIDMEM_ISRECTANGULAR) || pvm->fpEnd < pvm->fpStart)
        return FALSE;

    ullSize = min((ULONGLONG)(pvm->fpEnd - pvm->fpStart) + 1, cjLimit);
    cPages = (ULONG)(min(ullSize, MAXULONG) / PAGE_SIZE);
    if (cPages == 0)
        return FALSE;
    cPagesMin = min(cPages, VIDMEM_COMMIT_PAGES);

    for (; cPages >= cPagesMin; cPages /= 2)
    {
        Address = pAgp->Agp.AgpReservePhysical(pAgp->Context, cPages, Caching, &pvReservation);
        if (pvReservation != NULL)
            break;
    }
    if (pvReservation == NULL)
        return FALSE;

    cjMask = (cPages + VIDMEM_COMMIT_PAGES * 8 - 1) / (VIDMEM_COMMIT_PAGES * 8);
    pjMask = VIDMEM_pvAllocNode(cjMask);
    if (pjMask != NULL && Address.QuadPart > 0 &&
        (ULONGLONG)Address.QuadPart + (ULONGLONG)cPages * PAGE_SIZE - 1 <= (FLATPTR)-1)
    {
        pvm->fpStart = (FLATPTR)Address.QuadPart;
        pvm->fpEnd = pvm->fpStart + cPages * PAGE_SIZE - 1;
        if (VIDMEM_bCreateHeap(pvm, cPages * PAGE_SIZE, 0))
        {
            pHeap = CONTAINING_RECORD(pvm->lpHeap, ENGVIDMEMHEAP, vmh);
            pHeap->pAgp = pAgp;
            pHeap->fpDriverStart = fpDriverStart;
            pHeap->fpDriverEnd = fpDriverEnd;
            pHeap->vmh.fpGARTLin = pvm->fpStart;
            pHeap->vmh.fpGARTDev = pvm->fpStart;
            pHeap->vmh.liPhysAGPBase = Address;
            pHeap->vmh.pvPhysRsrv = pvReservation;
            pHeap->vmh.pAgpCommitMask = pjMask;
            pHeap->vmh.dwAgpCommitMaskSize = cjMask;
            return TRUE;
        }
        pvm->fpStart = fpDriverStart;
        pvm->fpEnd = fpDriverEnd;
    }
    VIDMEM_vFreeNode(pjMask);
    pAgp->Agp.AgpReleasePhysical(pAgp->Context, pvReservation);
    return FALSE;
}

VOID
VIDMEM_vDeleteHeap(
    _Inout_ PVIDEOMEMORY pvm)
{
    PENGVIDMEMHEAP pHeap;
    LPVMEML pLinear;
    LPVMEMR pRectangle;
    LPVOID apvList[2];
    ULONG i;

    if (!(pvm->dwFlags & VIDMEM_ISHEAP))
        return;

    ASSERT(pvm->lpHeap != NULL);
    pHeap = CONTAINING_RECORD(pvm->lpHeap, ENGVIDMEMHEAP, vmh);
    VIDMEM_vDisableHeap(pvm);

    if (pHeap->cjUsed != 0)
        ERR("The display driver left %lu bytes of video memory allocated\n", pHeap->cjUsed);

    apvList[0] = pHeap->vmh.freeList;
    apvList[1] = pHeap->vmh.allocList;
    for (i = 0; i < RTL_NUMBER_OF(apvList); i++)
    {
        if (pHeap->vmh.dwFlags & VMEMHEAP_LINEAR)
        {
            while ((pLinear = apvList[i]) != NULL)
            {
                apvList[i] = pLinear->next;
                VIDMEM_vFreeNode(pLinear);
            }
        }
        else
        {
            while ((pRectangle = apvList[i]) != NULL)
            {
                apvList[i] = pRectangle->next;
                VIDMEM_vFreeNode(pRectangle);
            }
        }
    }
    if (pHeap->pAgp != NULL)
    {
        pvm->fpStart = pHeap->fpDriverStart;
        pvm->fpEnd = pHeap->fpDriverEnd;
        pHeap->pAgp->Agp.AgpReleasePhysical(pHeap->pAgp->Context, pHeap->vmh.pvPhysRsrv);
        VIDMEM_vFreeNode(pHeap->vmh.pAgpCommitMask);
    }
    EngDeleteSemaphore(pHeap->hsem);
    ExFreePoolWithTag(pHeap, GDITAG_VIDMEM);
}

FLATPTR
APIENTRY
HeapVidMemAllocAligned(
    LPVIDMEM lpVidMem,
    DWORD dwWidth,
    DWORD dwHeight,
    LPSURFACEALIGNMENT lpAlignment,
    LPLONG lpNewPitch)
{
    PVIDEOMEMORY pvm = (PVIDEOMEMORY)lpVidMem;

    if (pvm == NULL || !(pvm->dwFlags & VIDMEM_ISHEAP))
        return 0;

    ASSERT(pvm->lpHeap != NULL);
    return VIDMEM_fpAllocate(pvm->lpHeap, dwWidth, dwHeight, lpAlignment, lpNewPitch, NULL);
}

VOID
APIENTRY
VidMemFree(
    LPVMEMHEAP pvmh,
    FLATPTR ptr)
{
    PENGVIDMEMHEAP pHeap;

    if (pvmh == NULL || ptr == 0)
        return;

    pHeap = CONTAINING_RECORD(pvmh, ENGVIDMEMHEAP, vmh);
    EngAcquireSemaphore(pHeap->hsem);
    if (pvmh->dwFlags & VMEMHEAP_LINEAR)
        VIDMEM_vFreeLinear(pHeap, ptr);
    else
        VIDMEM_vFreeRectangular(pHeap, ptr);
    EngReleaseSemaphore(pHeap->hsem);
}
