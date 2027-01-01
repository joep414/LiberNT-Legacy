/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A present with moves reaches the miniport without extra damage, and a move that cannot be passed on becomes damage
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/display.c"
#include <hostrt.h>

#define W 64
#define H 48

typedef enum _PATH
{
    PathDisplayOnly,
    PathFullMiniport,
    PathSharedPrimary,
    PathFirmware
} PATH;

static ULONG Pixels[H][W], Front[H][W];
static DXGKP_SOURCE_DISPLAY Display;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static PATH Path;
static ULONG Presents, MovesSeen, DirtyPixels, Snapshots, Callbacks, References, Frames;

PVOID MmSystemRangeStart = (PVOID)0x1000;

BOOLEAN DxgkpBootLogHoldsDisplay(VOID) { return FALSE; }
ULONG64 DxgkVidPnGetCompositorGeneration(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source) { return 0; }
LONG DxgkPresentGetSourceEpoch(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source) { return 7; }

BOOLEAN
DxgkAcquireMiniportCallback(PDXGKRNL_ADAPTER a)
{
    Callbacks++;
    return TRUE;
}

VOID
DxgkReleaseMiniportCallback(PDXGKRNL_ADAPTER a)
{
    Callbacks--;
}

VOID
DxgkPresentAccountFrame(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source, LONG Epoch)
{
    HOST_CHECK(Source == 0 && Epoch == 7);
    Frames++;
}

BOOLEAN
DxgkVidPnGetSourceDesktopSize(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source, PULONG Width, PULONG Height)
{
    *Width = W;
    *Height = H;
    return TRUE;
}

NTSTATUS
DxgkpAcquireSharedSurfaceSnapshot(PDXGKRNL_ADAPTER a, PDXGKRNL_SHARED_SURFACE_SNAPSHOT Snapshot)
{
    RtlZeroMemory(Snapshot, sizeof(*Snapshot));
    Snapshot->CommittedWidth = W;
    Snapshot->CommittedHeight = H;
    Snapshot->DesktopSize.cx = W;
    Snapshot->DesktopSize.cy = H;
    Snapshot->PostDisplayVirtualAddress = Front;
    Snapshot->PostDisplayMappingSize = sizeof(Front);
    Snapshot->PostDisplayPitch = W * sizeof(ULONG);
    Snapshot->VidPnCommitted = TRUE;
    Snapshots++;
    return STATUS_SUCCESS;
}

VOID
DxgkpReleaseSharedSurfaceSnapshot(PDXGKRNL_SHARED_SURFACE_SNAPSHOT Snapshot)
{
    Snapshots--;
}

static VOID
Apply(const DXGKARG_PRESENT_DISPLAYONLY *Present)
{
    static ULONG Old[H][W];
    LONG x, y;
    ULONG i;

    Presents++;
    HOST_CHECK(Present->pSource == Pixels && Present->Pitch == W * sizeof(ULONG));
    HOST_CHECK(Present->NumMoves != 0 || Present->NumDirtyRects != 0);
    HOST_CHECK((Present->NumMoves != 0) == (Present->pMoves != NULL));
    HOST_CHECK((Present->NumDirtyRects != 0) == (Present->pDirtyRect != NULL));
    HOST_CHECK(Present->NumDirtyRects <= DXGK_DIRTY_RECT_SLOTS);
    for (i = 0; i < Present->NumMoves; i++, MovesSeen++)
    {
        const D3DKMT_MOVE_RECT *Move = &Present->pMoves[i];

        RtlCopyMemory(Old, Front, sizeof(Old));
        for (y = Move->DestRect.top; y < Move->DestRect.bottom; y++)
            for (x = Move->DestRect.left; x < Move->DestRect.right; x++)
                Front[y][x] = Old[Move->SourcePoint.y + y - Move->DestRect.top][Move->SourcePoint.x + x - Move->DestRect.left];
    }
    for (i = 0; i < Present->NumDirtyRects; i++)
    {
        const RECT *Rect = &Present->pDirtyRect[i];

        HOST_CHECK(Rect->left >= 0 && Rect->top >= 0 && Rect->right <= W && Rect->bottom <= H);
        HOST_CHECK(Rect->left < Rect->right && Rect->top < Rect->bottom);
        for (y = Rect->top; y < Rect->bottom; y++)
            for (x = Rect->left; x < Rect->right; x++, DirtyPixels++)
                Front[y][x] = Pixels[y][x];
    }
}

static NTSTATUS APIENTRY
DriverPresent(PVOID Context, const DXGKARG_PRESENT_DISPLAYONLY *Present)
{
    HOST_CHECK(Context == &Miniport);
    HOST_CHECK(Path == PathDisplayOnly || Path == PathFullMiniport);
    Apply(Present);
    return STATUS_SUCCESS;
}

static VOID NTAPI Reference(PVOID Context) { References++; }
static VOID NTAPI Dereference(PVOID Context) { References--; }

static NTSTATUS APIENTRY
DriverQueryInterface(CONST PVOID Context, PQUERY_INTERFACE Query)
{
    PRXGK_SHADOW_PRESENT_INTERFACE Interface = (PRXGK_SHADOW_PRESENT_INTERFACE)Query->Interface;

    Interface->Size = sizeof(*Interface);
    Interface->Version = Query->Version;
    Interface->Context = Context;
    Interface->InterfaceReference = Reference;
    Interface->InterfaceDereference = Dereference;
    Interface->Present = DriverPresent;
    Reference(Context);
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkpPresentDisplayOnlyToSharedPrimary(PDXGKRNL_ADAPTER a, const DXGKRNL_SHARED_SURFACE_SNAPSHOT *Snapshot,
                                       const DXGKARG_PRESENT_DISPLAYONLY *Present, ULONG64 CompositorGeneration)
{
    HOST_CHECK(Path == PathSharedPrimary || Path == PathFirmware);
    HOST_CHECK(Present->NumMoves == 0 && Present->NumDirtyRects != 0);
    if (Path == PathFirmware)
    {
        ULONG i;

        for (i = 0; i < Present->NumDirtyRects; i++)
            DirtyPixels += (Present->pDirtyRect[i].right - Present->pDirtyRect[i].left) *
                           (Present->pDirtyRect[i].bottom - Present->pDirtyRect[i].top);
        return STATUS_NOT_SUPPORTED;
    }
    Apply(Present);
    return STATUS_SUCCESS;
}

static NTSTATUS
Send(ULONG Flags, const RECTL *Rects, ULONG RectCount, const DWM_MOVE_RECT *Moves, ULONG MoveCount)
{
    static union
    {
        DXGK_PRESENT_DIRTY_RECTS_INPUT Input;
        UCHAR Bytes[FIELD_OFFSET(DXGK_PRESENT_DIRTY_RECTS_INPUT, Rects) + DXGK_PRESENT_DIRTY_MAX_RECTS * sizeof(RECTL)];
    } Buffer;
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    ULONG Length = FIELD_OFFSET(DXGK_PRESENT_DIRTY_RECTS_INPUT, Rects) + RectCount * sizeof(RECTL);
    NTSTATUS Status;

    RtlZeroMemory(&Buffer, sizeof(Buffer));
    Buffer.Input.StructSize = Length;
    Buffer.Input.Flags = Flags;
    Buffer.Input.RectCount = RectCount;
    Buffer.Input.SourcePitch = W * sizeof(ULONG);
    Buffer.Input.SourceSize = sizeof(Pixels);
    Buffer.Input.Source = (ULONG_PTR)Pixels;
    Buffer.Input.MoveCount = MoveCount;
    if (Moves != NULL)
        RtlCopyMemory(Buffer.Input.Moves, Moves, MoveCount * sizeof(*Moves));
    if (Rects != NULL)
        RtlCopyMemory(Buffer.Input.Rects, Rects, RectCount * sizeof(*Rects));

    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_VIDEO_DXGK_PRESENT_DIRTY_RECT;
    Stack->Parameters.DeviceIoControl.InputBufferLength = Length;
    IoSetNextIrpStackLocation(Irp);
    Irp->RequestorMode = KernelMode;
    Irp->AssociatedIrp.SystemBuffer = &Buffer;
    Status = DxgkpSourceDisplayDispatch(&Display, Irp);
    IoFreeIrp(Irp);
    return Status;
}

static VOID
DrawMove(const DWM_MOVE_RECT *Move)
{
    static ULONG Old[H][W];
    LONG x, y, dx = Move->SourcePoint.x - Move->DestRect.left, dy = Move->SourcePoint.y - Move->DestRect.top;

    RtlCopyMemory(Old, Pixels, sizeof(Old));
    for (y = max(Move->DestRect.top, 0); y < min(Move->DestRect.bottom, H); y++)
        for (x = max(Move->DestRect.left, 0); x < min(Move->DestRect.right, W); x++)
            Pixels[y][x] = x + dx >= 0 && x + dx < W && y + dy >= 0 && y + dy < H ? Old[y + dy][x + dx] : 0xABCDEF;
}

static VOID
Test(const char *Name, PATH TestPath, const RECTL *Rects, ULONG Count, const DWM_MOVE_RECT *Moves, ULONG MoveCount, ULONG ExpectedMoves,
     ULONG ExpectedDirty)
{
    NTSTATUS Status;
    ULONG i;
    LONG x, y;

    Path = TestPath;
    RtlZeroMemory(&Miniport, sizeof(Miniport));
    Miniport.IsDisplayOnlyDriver = TRUE;
    Miniport.UseDodLayout = Path != PathFullMiniport;
    Miniport.InitDataSize = sizeof(Miniport.InitData);
    if (Path == PathFullMiniport)
        Miniport.InitData.s.DxgkDdiQueryInterface = DriverQueryInterface;
    else if (Path == PathDisplayOnly)
        Miniport.InitData.dod.DxgkDdiPresentDisplayOnly = (PDXGKDDI_PRESENTDISPLAYONLY)DriverPresent;
    Adapter.MiniportContext = &Miniport;
    Adapter.MiniportDeviceContext = &Miniport;
    Presents = MovesSeen = DirtyPixels = Frames = 0;

    for (i = 0; i < W * H; i++)
        (&Pixels[0][0])[i] = (&Front[0][0])[i] = i * 2654435761u;
    for (i = 0; i < MoveCount; i++)
        DrawMove(&Moves[i]);
    for (i = 0; i < Count; i++)
        for (y = max(Rects[i].top, 0); y < min(Rects[i].bottom, H); y++)
            for (x = max(Rects[i].left, 0); x < min(Rects[i].right, W); x++)
                Pixels[y][x] ^= 0x123456;

    Status = Send(DXGK_PRESENT_DIRTY_FLUSH, Rects, Count, Moves, MoveCount);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: 0x%08X", Name, Status);
    HOST_CHECK_MSG(memcmp(Front, Pixels, sizeof(Front)) == 0, "%s: the screen differs from the source", Name);
    HOST_CHECK_MSG(MovesSeen == ExpectedMoves, "%s: %u move(s), not %u", Name, MovesSeen, ExpectedMoves);
    HOST_CHECK_MSG(DirtyPixels == ExpectedDirty, "%s: %u dirty pixel(s), not %u", Name, DirtyPixels, ExpectedDirty);
    HOST_CHECK_MSG(Presents == (Path != PathFirmware && (ExpectedMoves != 0 || ExpectedDirty != 0)), "%s: %u present(s)", Name, Presents);
    HOST_CHECK_MSG((Frames != 0) == (ExpectedMoves != 0 || ExpectedDirty != 0), "%s: %u frame(s)", Name, Frames);
    HOST_CHECK_MSG(Snapshots == 0 && Callbacks == 0 && References == 0, "%s: keeps %u snapshot(s), %u callback(s), %u reference(s)", Name,
                   Snapshots, Callbacks, References);
}

static VOID
Validate(const char *Name, ULONG Flags, ULONG RectCount, ULONG MoveCount, NTSTATUS Expected)
{
    NTSTATUS Status = Send(Flags, NULL, RectCount, NULL, MoveCount);

    HOST_CHECK_MSG(Status == Expected, "%s: 0x%08X, not 0x%08X", Name, Status, Expected);
}

int
main(void)
{
    static const DWM_MOVE_RECT Up = { { 0, 8 }, { 0, 0, 64, 40 } };
    static const DWM_MOVE_RECT Off = { { 0, 8 }, { 0, -8, 64, 8 } };
    static const DWM_MOVE_RECT Short = { { 0, 30 }, { 0, 0, 64, 40 } };
    static const DWM_MOVE_RECT Far = { { 5000, 0 }, { 0, 0, 16, 16 } };
    static const DWM_MOVE_RECT Corner = { { 5000, 0 }, { 48, 32, 64, 48 } };
    static const DWM_MOVE_RECT Nowhere = { { 0, 0 }, { 100, 100, 110, 110 } };
    static const DWM_MOVE_RECT Chain[2] = { { { 5000, 0 }, { 0, 0, 16, 16 } }, { { 0, 0 }, { 32, 0, 48, 16 } } };
    static const DWM_MOVE_RECT Two[2] = { { { 0, 8 }, { 0, 0, 64, 40 } }, { { 0, 0 }, { 32, 40, 64, 48 } } };
    static const RECTL Strip = { 0, 40, 64, 48 }, Full = { 0, 0, W, H }, Outside = { 100, 100, 110, 110 };
    RECTL Many[DXGK_DIRTY_RECT_SLOTS];
    LONG i;

    KeInitializeMutex(&Display.Mutex, 0);
    Display.Adapter = &Adapter;
    for (i = 0; i < DXGK_DIRTY_RECT_SLOTS; i++)
        Many[i] = (RECTL){ i % 32 * 2, 20 + i / 32 * 2, i % 32 * 2 + 1, 21 + i / 32 * 2 };

    Test("damage only", PathDisplayOnly, &Strip, 1, NULL, 0, 0, 64 * 8);
    Test("no rectangles and no moves", PathDisplayOnly, NULL, 0, NULL, 0, 0, W * H);
    Test("damage outside the screen", PathDisplayOnly, &Outside, 1, NULL, 0, 0, W * H);
    Test("move only", PathDisplayOnly, NULL, 0, &Up, 1, 1, 0);
    Test("two moves", PathDisplayOnly, NULL, 0, Two, 2, 2, 0);
    Test("move and damage", PathDisplayOnly, &Strip, 1, &Up, 1, 1, 64 * 8);
    Test("move covered by damage", PathDisplayOnly, &Full, 1, &Up, 1, 1, W * H);
    Test("target partly outside", PathDisplayOnly, NULL, 0, &Off, 1, 1, 0);
    Test("source partly outside", PathDisplayOnly, NULL, 0, &Short, 1, 1, 64 * 40);
    Test("rejected move", PathDisplayOnly, NULL, 0, &Far, 1, 0, 16 * 16);
    Test("rejected move covered by damage", PathDisplayOnly, &Full, 1, &Far, 1, 0, W * H);
    Test("move nowhere on the screen", PathDisplayOnly, NULL, 0, &Nowhere, 1, 0, 0);
    Test("move out of a rejected move", PathDisplayOnly, NULL, 0, Chain, 2, 1, 2 * 16 * 16);
    Test("rejected move with full damage slots", PathDisplayOnly, Many, DXGK_DIRTY_RECT_SLOTS, &Far, 1, 0, 63 + 63 * 23);
    Test("rejected move beyond full damage slots", PathDisplayOnly, Many, DXGK_DIRTY_RECT_SLOTS, &Corner, 1, 0, 63 + 16 * 26);
    Test("full miniport", PathFullMiniport, NULL, 0, &Up, 1, 0, 64 * 40);
    Test("full miniport with damage", PathFullMiniport, &Strip, 1, &Up, 1, 0, W * H);
    Test("shared primary", PathSharedPrimary, NULL, 0, &Up, 1, 0, 64 * 40);
    Test("shared primary with damage", PathSharedPrimary, &Strip, 1, &Up, 1, 0, W * H);
    Test("firmware framebuffer", PathFirmware, NULL, 0, &Up, 1, 0, 64 * 40);

    Validate("damage", DXGK_PRESENT_DIRTY_FLUSH, 1, 0, STATUS_SUCCESS);
    Validate("move without damage", DXGK_PRESENT_DIRTY_FLUSH, 0, 1, STATUS_SUCCESS);
    Validate("most moves", DXGK_PRESENT_DIRTY_FLUSH, 1, DWM_PRESENT_MAX_MOVES, STATUS_SUCCESS);
    Validate("too many moves", DXGK_PRESENT_DIRTY_FLUSH, 1, DWM_PRESENT_MAX_MOVES + 1, STATUS_INVALID_PARAMETER);
    Validate("moves without a flush", 0, 1, 1, STATUS_INVALID_PARAMETER);
    return HOST_CHECK_DONE();
}
