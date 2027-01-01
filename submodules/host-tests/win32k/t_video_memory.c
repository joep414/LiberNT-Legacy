/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Video memory heaps of XDDM display drivers place surfaces without overlap or leaks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/vidmem.c"
#include <hostrt.h>

static LONG cErrors, cSemaphores, cHeld, Baseline;

#define Expect(Name, Ok) HOST_CHECK_MSG(Ok, "%s", Name)

static LONG Leaked(VOID)
{
    return (LONG)(HostPoolAllocations - HostPoolFrees) - Baseline;
}

ULONG __cdecl DbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, ...)
{
    cErrors++;
    return 0;
}

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }

HSEMAPHORE APIENTRY EngCreateSemaphore(VOID)
{
    PLONG Lock = ExAllocatePoolZero(PagedPool, sizeof(LONG), 'mesH');

    if (Lock != NULL)
        cSemaphores++;
    return (HSEMAPHORE)Lock;
}

VOID APIENTRY EngDeleteSemaphore(HSEMAPHORE hsem)
{
    HOST_CHECK(*(PLONG)hsem == 0);
    cSemaphores--;
    ExFreePoolWithTag(hsem, 'mesH');
}

VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE hsem)
{
    HOST_CHECK(*(PLONG)hsem == 0);
    (*(PLONG)hsem)++;
    cHeld++;
}

VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE hsem)
{
    HOST_CHECK(*(PLONG)hsem > 0);
    (*(PLONG)hsem)--;
    cHeld--;
}

BOOL APIENTRY EngIsSemaphoreOwnedByCurrentThread(HSEMAPHORE hsem)
{
    return *(PLONG)hsem != 0;
}

static uint32_t Seed = 1;
static uint32_t Random(uint32_t n) { Seed = Seed * 1103515245u + 12345u; return (Seed >> 8) % n; }
static VIDEOMEMORY Linear(FLATPTR Start, DWORD cj)
{
    VIDEOMEMORY vm = {0};
    vm.dwFlags = VIDMEM_ISLINEAR; vm.fpStart = Start; vm.fpEnd = Start + cj - 1;
    return vm;
}
static VIDEOMEMORY Rectangular(FLATPTR Start, DWORD cjWidth, DWORD cLines)
{
    VIDEOMEMORY vm = {0};
    vm.dwFlags = VIDMEM_ISRECTANGULAR; vm.fpStart = Start; vm.fpEnd = 0; vm.dwWidth = cjWidth; vm.lpHeap = NULL; vm.dwHeight = cLines;
    return vm;
}
static FLATPTR Alloc(VIDEOMEMORY *pvm, DWORD cx, DWORD cy, SURFACEALIGNMENT *psa, LONG *pl)
{
    return HeapVidMemAllocAligned((LPVIDMEM)pvm, cx, cy, psa, pl);
}

#define AGP_BASE 0xE0000000u
#define AGP_PAGES 64
static struct { ULONG Pages, Limit, Calls, FailCommit; VIDEO_PORT_CACHE_TYPE Type; LONG64 Base; UCHAR Committed[AGP_PAGES]; } Agp;

static PHYSICAL_ADDRESS NTAPI AgpReservePhysical(PVOID Context, ULONG Pages, VIDEO_PORT_CACHE_TYPE Type, PVOID *Reservation)
{
    PHYSICAL_ADDRESS Address = {{0}};

    HOST_CHECK(Context == &Agp && Pages != 0 && Agp.Pages == 0);
    *Reservation = NULL;
    if (Pages > Agp.Limit)
        return Address;
    Agp.Pages = Pages;
    Agp.Type = Type;
    *Reservation = Agp.Committed;
    Address.QuadPart = Agp.Base;
    return Address;
}

static VOID NTAPI AgpReleasePhysical(PVOID Context, PVOID Reservation)
{
    HOST_CHECK(Context == &Agp && Reservation == Agp.Committed && Agp.Pages != 0);
    Agp.Pages = 0;
    RtlZeroMemory(Agp.Committed, sizeof(Agp.Committed));
}

static BOOLEAN NTAPI AgpCommitPhysical(PVOID Context, PVOID Reservation, ULONG Pages, ULONG Offset)
{
    ULONG i;

    HOST_CHECK(Context == &Agp && Reservation == Agp.Committed);
    HOST_CHECK_MSG(cHeld == 1, "pages are committed under the lock of the heap");
    HOST_CHECK(Pages != 0 && Offset + Pages <= Agp.Pages);
    Agp.Calls++;
    if (Agp.FailCommit != 0)
        return FALSE;
    for (i = Offset; i < Offset + Pages; i++)
        HOST_CHECK_MSG(Agp.Committed[i]++ == 0, "page %u is committed twice", i);
    return TRUE;
}

static const WIN32K_AGP_SERVICES AgpServices =
{
    .Context = &Agp,
    .Agp = { .AgpReservePhysical = AgpReservePhysical, .AgpReleasePhysical = AgpReleasePhysical, .AgpCommitPhysical = AgpCommitPhysical },
};

static VIDEOMEMORY Nonlocal(DWORD cPages, DWORD dwFlags)
{
    VIDEOMEMORY vm = Linear(0, cPages * PAGE_SIZE);

    RtlZeroMemory(&Agp, sizeof(Agp));
    Agp.Limit = AGP_PAGES;
    Agp.Base = AGP_BASE;
    vm.dwFlags |= VIDMEM_ISNONLOCAL | dwFlags;
    VIDMEM_bInitializeHeap(&vm, 4096);
    return vm;
}

static ULONG CommittedPages(void)
{
    ULONG i, n = 0;

    for (i = 0; i < AGP_PAGES; i++)
        n += Agp.Committed[i];
    return n;
}

static void TestAgpHeap(void)
{
    VIDEOMEMORY vm = Nonlocal(AGP_PAGES, VIDMEM_ISWC);
    DWORD cjTotal, cjFree;
    FLATPTR a, b;
    LONG lPitch;
    int n, bOk = 1;

    Expect("a nonlocal heap starts disabled", (vm.dwFlags & VIDMEM_HEAPDISABLED) && Agp.Pages == 0);
    Expect("AGP memory enables it", VIDMEM_bInitializeAgpHeap(&vm, &AgpServices, MAXULONG) &&
           (vm.dwFlags & (VIDMEM_ISHEAP | VIDMEM_HEAPDISABLED | VIDMEM_ISNONLOCAL)) == (VIDMEM_ISHEAP | VIDMEM_ISNONLOCAL));
    Expect("the whole heap is reserved write-combined", Agp.Pages == AGP_PAGES && Agp.Type == VpWriteCombined && Agp.Calls == 0);
    Expect("the heap lies at the aperture", vm.fpStart == AGP_BASE && vm.fpEnd == AGP_BASE + AGP_PAGES * PAGE_SIZE - 1);
    Expect("the driver sees the aperture", vm.lpHeap->fpGARTLin == AGP_BASE && vm.lpHeap->fpGARTDev == AGP_BASE &&
           vm.lpHeap->liPhysAGPBase.QuadPart == AGP_BASE && vm.lpHeap->pvPhysRsrv == Agp.Committed);
    a = Alloc(&vm, 4096, 1, NULL, &lPitch);
    Expect("the first surface commits one block", a == AGP_BASE && CommittedPages() == 16 && Agp.Calls == 1 && vm.lpHeap->dwCommitedSize == 0x10000);
    b = Alloc(&vm, 4096, 40, NULL, &lPitch);
    Expect("a larger surface commits what is missing at once", b == AGP_BASE + 4096 && CommittedPages() == 48 && Agp.Calls == 2);
    VidMemFree(vm.lpHeap, b);
    Expect("freed memory stays committed", CommittedPages() == 48);
    b = Alloc(&vm, 4096, 40, NULL, &lPitch);
    Expect("committed memory is used again", b != 0 && Agp.Calls == 2);
    Agp.FailCommit = 1;
    Expect("a surface without memory fails", Alloc(&vm, 4096, 20, NULL, &lPitch) == 0 && cHeld == 0);
    VIDMEM_vQueryUsage(vm.lpHeap, &cjTotal, &cjFree);
    Expect("and leaves its space free", cjTotal == AGP_PAGES * PAGE_SIZE && cjFree == cjTotal - 41 * PAGE_SIZE);
    Agp.FailCommit = 0;
    Expect("until there is memory", Alloc(&vm, 4096, 23, NULL, &lPitch) != 0 && CommittedPages() == AGP_PAGES);
    cErrors = 0;
    VIDMEM_vDeleteHeap(&vm);
    Expect("a deleted heap gives the aperture back", Agp.Pages == 0 && vm.fpStart == 0 && vm.fpEnd == AGP_PAGES * PAGE_SIZE - 1 &&
           (vm.dwFlags & (VIDMEM_ISHEAP | VIDMEM_HEAPDISABLED)) == VIDMEM_HEAPDISABLED);
    Expect("AGP heaps leak nothing", Leaked() == 0 && cSemaphores == 0 && cHeld == 0);

    Expect("a heap can be enabled again", VIDMEM_bInitializeAgpHeap(&vm, &AgpServices, 20 * PAGE_SIZE + 5));
    Expect("the policy limits the heap", Agp.Pages == 20 && vm.fpEnd == AGP_BASE + 20 * PAGE_SIZE - 1 && vm.lpHeap->dwTotalSize == 20 * PAGE_SIZE);
    Expect("the last block may be short", Alloc(&vm, 4096, 20, NULL, &lPitch) != 0 && CommittedPages() == 20);
    cErrors = 0;
    VIDMEM_vDeleteHeap(&vm);

    vm = Nonlocal(AGP_PAGES, 0);
    Agp.Limit = 40;
    Expect("a full aperture gives a smaller heap", VIDMEM_bInitializeAgpHeap(&vm, &AgpServices, MAXULONG) && Agp.Pages == 32 && Agp.Type == VpNonCached);
    VIDMEM_vDeleteHeap(&vm);
    Agp.Limit = 15;
    Expect("a heap smaller than a block is not worth it", !VIDMEM_bInitializeAgpHeap(&vm, &AgpServices, MAXULONG) && Agp.Pages == 0 && (vm.dwFlags & VIDMEM_HEAPDISABLED));
    Agp.Limit = AGP_PAGES;
    Expect("no memory allowed means no heap", !VIDMEM_bInitializeAgpHeap(&vm, &AgpServices, PAGE_SIZE - 1) && Agp.Pages == 0);
    vm = Nonlocal(4, 0);
    Expect("a driver may ask for a small heap", VIDMEM_bInitializeAgpHeap(&vm, &AgpServices, MAXULONG) && Agp.Pages == 4);
    VIDMEM_vDeleteHeap(&vm);
    vm = Rectangular(0, 4096, 64);
    vm.dwFlags |= VIDMEM_ISNONLOCAL;
    VIDMEM_bInitializeHeap(&vm, 4096);
    Expect("a rectangular nonlocal heap is refused", !VIDMEM_bInitializeAgpHeap(&vm, &AgpServices, MAXULONG) && Agp.Pages == 0);

    for (n = 0; n < 4; n++)
    {
        vm = Nonlocal(AGP_PAGES, 0);
        HostPoolFailAfter = n;
        bOk &= !VIDMEM_bInitializeAgpHeap(&vm, &AgpServices, MAXULONG) && Agp.Pages == 0 && vm.lpHeap == NULL && vm.fpStart == 0 &&
               (vm.dwFlags & VIDMEM_HEAPDISABLED);
        HostPoolFailAfter = -1;
        bOk &= Leaked() == 0 && cSemaphores == 0;
    }
    Expect("an AGP heap that cannot be built gives everything back", bOk);
}

static void TestLinearBasics(void)
{
    VIDEOMEMORY vm = Linear(0x300000, 0x10000);
    SURFACEALIGNMENT sa = {0};
    LONG lPitch = 77;
    DWORD cjTotal, cjFree;
    FLATPTR a, b, c;

    Expect("a linear heap initializes", VIDMEM_bInitializeHeap(&vm, 4096));
    Expect("a heap is marked as one", (vm.dwFlags & (VIDMEM_ISHEAP | VIDMEM_HEAPDISABLED)) == VIDMEM_ISHEAP);
    a = Alloc(&vm, 97, 10, NULL, &lPitch);
    Expect("the first surface starts at the heap", a == 0x300000);
    Expect("a 97 byte line has a pitch of 100", lPitch == 100);
    sa.Linear.dwStartAlignment = 256; sa.Linear.dwPitchAlignment = 64;
    b = Alloc(&vm, 100, 4, &sa, &lPitch);
    Expect("the start alignment is respected", b != 0 && b % 256 == 0);
    Expect("the pitch alignment is respected", lPitch == 128);
    sa.Linear.dwStartAlignment = 48; sa.Linear.dwPitchAlignment = 6;
    c = Alloc(&vm, 13, 2, &sa, &lPitch);
    Expect("alignments need not be powers of two", c != 0 && c % 48 == 0 && lPitch == 24);
    VIDMEM_vQueryUsage(vm.lpHeap, &cjTotal, &cjFree);
    Expect("usage counts every surface", cjTotal == 0x10000 && cjFree == 0x10000 - 1000 - 512 - 48);
    lPitch = 77;
    Expect("a surface larger than the heap fails", Alloc(&vm, 0x10000, 2, NULL, &lPitch) == 0 && lPitch == 77);
    Expect("a size that overflows 32 bits fails", Alloc(&vm, 0x10004, 0x10000, NULL, NULL) == 0);
    Expect("a pitch that overflows fails", Alloc(&vm, 0xffffffff, 1, NULL, NULL) == 0);
    Expect("an empty surface fails", Alloc(&vm, 0, 5, NULL, NULL) == 0 && Alloc(&vm, 5, 0, NULL, NULL) == 0);
    VidMemFree(vm.lpHeap, b); VidMemFree(vm.lpHeap, a); VidMemFree(vm.lpHeap, c);
    a = Alloc(&vm, 0x10000, 1, NULL, NULL);
    Expect("freed memory joins again", a == 0x300000);
    Expect("a full heap fails", Alloc(&vm, 4, 1, NULL, NULL) == 0);
    cErrors = 0;
    VidMemFree(vm.lpHeap, a + 4);
    VidMemFree(vm.lpHeap, 0);
    VidMemFree(NULL, a);
    Expect("freeing an unknown address is reported and changes nothing", cErrors == 1 && Alloc(&vm, 4, 1, NULL, NULL) == 0);
    VIDMEM_vDeleteHeap(&vm);
    Expect("a deleted heap is disabled", vm.lpHeap == NULL && (vm.dwFlags & (VIDMEM_ISHEAP | VIDMEM_HEAPDISABLED)) == VIDMEM_HEAPDISABLED);
    Expect("a disabled heap allocates nothing", Alloc(&vm, 4, 1, NULL, NULL) == 0 && Alloc(NULL, 4, 1, NULL, NULL) == 0);
    VIDMEM_vDeleteHeap(&vm);
    Expect("nothing leaks", Leaked() == 0 && cSemaphores == 0 && cHeld == 0);
}

static void TestInvalidHeaps(void)
{
    VIDEOMEMORY vm = Linear(0x1000, 0x1000);
    vm.dwFlags |= VIDMEM_ISNONLOCAL;
    Expect("a nonlocal heap is disabled", !VIDMEM_bInitializeHeap(&vm, 4096) && (vm.dwFlags & VIDMEM_HEAPDISABLED) && vm.lpHeap == NULL);
    vm = Linear(0x1000, 0x1000); vm.fpEnd = 0xfff - 1;
    Expect("an end below the start is disabled", !VIDMEM_bInitializeHeap(&vm, 4096) && vm.lpHeap == NULL);
    vm = Rectangular(0x1000, 0, 5);
    Expect("a rectangle without width is disabled", !VIDMEM_bInitializeHeap(&vm, 4096) && vm.lpHeap == NULL);
    vm = Rectangular(0x1000, 64, 0);
    Expect("a rectangle without height is disabled", !VIDMEM_bInitializeHeap(&vm, 4096) && vm.lpHeap == NULL);
    vm = Rectangular(0x1000, 4097, 5);
    Expect("a rectangle wider than the pitch is disabled", !VIDMEM_bInitializeHeap(&vm, 4096) && vm.lpHeap == NULL);
    Expect("invalid heaps leak nothing", Leaked() == 0 && cSemaphores == 0);
}

static void TestZeroOffset(void)
{
    VIDEOMEMORY vm = Linear(0, 0x1000);
    FLATPTR a;
    Expect("a heap may start at offset zero", VIDMEM_bInitializeHeap(&vm, 4096));
    a = Alloc(&vm, 16, 1, NULL, NULL);
    Expect("no surface sits at offset zero, which means failure", a != 0 && Alloc(&vm, 4096 - 20, 1, NULL, NULL) != 0);
    VIDMEM_vDeleteHeap(&vm);
    vm = Rectangular(0, 64, 8);
    Expect("a rectangular heap may start at offset zero", VIDMEM_bInitializeHeap(&vm, 256));
    a = Alloc(&vm, 64, 7, NULL, NULL);
    Expect("no rectangle sits at offset zero", a == 256);
    VIDMEM_vDeleteHeap(&vm);
    Expect("heaps with live surfaces are freed whole", Leaked() == 0 && cSemaphores == 0);
}

static void TestRectangularBasics(void)
{
    VIDEOMEMORY vm = Rectangular(4096 * 768 + 1024, 3072, 256);
    SURFACEALIGNMENT sa = {0};
    LONG lPitch = 0;
    FLATPTR a, b, c;
    DWORD cjTotal, cjFree;
    Expect("a rectangular heap initializes", VIDMEM_bInitializeHeap(&vm, -4096));
    a = Alloc(&vm, 101, 10, NULL, &lPitch);
    Expect("rectangles use the display pitch", a == 4096 * 768 + 1024 && lPitch == 4096);
    sa.Rectangular.dwXAlignment = 256; sa.Rectangular.dwYAlignment = 16;
    b = Alloc(&vm, 1000, 33, &sa, &lPitch);
    Expect("the rectangular alignments are respected", b != 0 && (b % 4096) % 256 == 0 && (b / 4096 - 768) % 16 == 0);
    Expect("a rectangle wider than the heap fails", Alloc(&vm, 3073, 1, NULL, NULL) == 0);
    Expect("a rectangle taller than the heap fails", Alloc(&vm, 4, 257, NULL, NULL) == 0);
    VIDMEM_vQueryUsage(vm.lpHeap, &cjTotal, &cjFree);
    Expect("rectangles are counted", cjTotal == 3072 * 256 && cjFree == 3072 * 256 - 1040 - 33000);
    VidMemFree(vm.lpHeap, a); VidMemFree(vm.lpHeap, b);
    c = Alloc(&vm, 3072, 256, NULL, NULL);
    Expect("an empty rectangular heap is whole again", c == 4096 * 768 + 1024);
    VidMemFree(vm.lpHeap, c);
    VIDMEM_vDeleteHeap(&vm);

    /* One heap for each buffer of a flip chain, starting at any line */
    vm = Rectangular(0x1010000, 2048, 768);
    sa.Rectangular.dwXAlignment = sa.Rectangular.dwYAlignment = 128;
    Expect("lines are aligned from the start of the heap", VIDMEM_bInitializeHeap(&vm, 4096) &&
           Alloc(&vm, 2048, 768, &sa, &lPitch) == 0x1010000 && lPitch == 4096);
    VIDMEM_vDeleteHeap(&vm);
    Expect("rectangles leak nothing", Leaked() == 0 && cSemaphores == 0 && cHeld == 0);
}

#define HEAP_W 512
#define HEAP_H 128
static BYTE Map[HEAP_H][HEAP_W];
static int Mark(DWORD x, DWORD y, DWORD cx, DWORD cy, BYTE bFrom, BYTE bTo)
{
    DWORD i, j;
    if (x + cx > HEAP_W || y + cy > HEAP_H) return 0;
    for (j = y; j < y + cy; j++) for (i = x; i < x + cx; i++) { if (Map[j][i] != bFrom) return 0; Map[j][i] = bTo; }
    return 1;
}
static int MarkLinear(DWORD o, DWORD cj, BYTE bFrom, BYTE bTo)
{
    if (o + cj > sizeof(Map)) return 0;
    while (cj--) { if (((BYTE *)Map)[o] != bFrom) return 0; ((BYTE *)Map)[o++] = bTo; }
    return 1;
}
static void TestRandom(int bRect)
{
    static struct { FLATPTR fp; DWORD cx, cy; LONG lPitch; } a[200];
    FLATPTR fpBase = bRect ? 1024 * 600 + 256 : 0x12340;
    VIDEOMEMORY vm = bRect ? Rectangular(fpBase, HEAP_W, HEAP_H) : Linear(fpBase, HEAP_W * HEAP_H);
    int c = 0, n, bOk = 1, cGood = 0;
    DWORD cjTotal, cjFree, cjUsed = 0;
    memset(Map, 0, sizeof(Map));
    Expect("random heap initializes", VIDMEM_bInitializeHeap(&vm, 1024));
    for (n = 0; n < 60000 && bOk; n++)
    {
        if (c == 200 || (c && Random(100) < 48))
        {
            int i = Random(c);
            DWORD o = (DWORD)(a[i].fp - fpBase);
            VidMemFree(vm.lpHeap, a[i].fp);
            if (bRect) { bOk &= Mark(o % 1024, o / 1024, a[i].cx, a[i].cy, 1, 0); cjUsed -= a[i].cx * a[i].cy; }
            else { bOk &= MarkLinear(o, a[i].lPitch * a[i].cy, 1, 0); cjUsed -= a[i].lPitch * a[i].cy; }
            a[i] = a[--c];
        }
        else
        {
            SURFACEALIGNMENT sa = {0};
            DWORD cx = 1 + Random(90), cy = 1 + Random(24), o;
            FLATPTR fp; LONG l = 0;
            sa.Linear.dwStartAlignment = Random(3) ? 1u << Random(7) : 0;
            sa.Linear.dwPitchAlignment = Random(3) ? 1u << Random(4) : 0;
            HostPoolFailAfter = Random(10) == 0 ? (LONG)Random(3) : -1;
            fp = Alloc(&vm, cx, cy, &sa, &l);
            HostPoolFailAfter = -1;
            if (fp == 0) continue;
            cGood++;
            o = (DWORD)(fp - fpBase);
            if (bRect)
            {
                cx = (cx + 3) & ~3;
                bOk &= l == 1024 && Mark(o % 1024, o / 1024, cx, cy, 0, 1);
                if (sa.Rectangular.dwXAlignment) bOk &= (fp % 1024) % sa.Rectangular.dwXAlignment == 0;
                if (sa.Rectangular.dwYAlignment) bOk &= (o / 1024) % sa.Rectangular.dwYAlignment == 0;
                cjUsed += cx * cy;
            }
            else
            {
                bOk &= l >= (LONG)cx && l % 4 == 0 && MarkLinear(o, l * cy, 0, 1);
                if (sa.Linear.dwStartAlignment) bOk &= fp % sa.Linear.dwStartAlignment == 0;
                if (sa.Linear.dwPitchAlignment) bOk &= l % sa.Linear.dwPitchAlignment == 0;
                cjUsed += l * cy;
            }
            a[c].fp = fp; a[c].cx = cx; a[c].cy = cy; a[c++].lPitch = l;
        }
        VIDMEM_vQueryUsage(vm.lpHeap, &cjTotal, &cjFree);
        bOk &= cjTotal - cjFree == cjUsed;
    }
    Expect(bRect ? "random rectangles never overlap or leave the heap" : "random surfaces never overlap or leave the heap", bOk);
    Expect("most random surfaces fit", cGood > 10000);
    while (c) VidMemFree(vm.lpHeap, a[--c].fp);
    Expect("the heap is whole after random use", Alloc(&vm, bRect ? HEAP_W : HEAP_W * HEAP_H, bRect ? HEAP_H : 1, NULL, NULL) == fpBase);
    VIDMEM_vDeleteHeap(&vm);
    Expect("random use leaks nothing", Leaked() == 0 && cSemaphores == 0 && cHeld == 0);
}

static void TestLowMemory(void)
{
    int bRect, n, bOk = 1;
    for (bRect = 0; bRect < 2; bRect++)
        for (n = 0; n < 3; n++)
        {
            VIDEOMEMORY vm = bRect ? Rectangular(0x1000, 64, 8) : Linear(0x1000, 0x1000);
            HostPoolFailAfter = n;
            bOk &= !VIDMEM_bInitializeHeap(&vm, 64) && vm.lpHeap == NULL && (vm.dwFlags & VIDMEM_HEAPDISABLED);
            HostPoolFailAfter = -1;
            bOk &= Leaked() == 0 && cSemaphores == 0;
        }
    Expect("a heap that cannot be built is disabled without a leak", bOk);
}

int main(void)
{
    Baseline = (LONG)(HostPoolAllocations - HostPoolFrees);
    TestLinearBasics();
    TestInvalidHeaps();
    TestZeroOffset();
    TestRectangularBasics();
    TestRandom(0);
    TestRandom(1);
    TestLowMemory();
    TestAgpHeap();
    return HOST_CHECK_DONE();
}
