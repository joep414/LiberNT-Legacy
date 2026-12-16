/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A screen-to-screen copy is presented as a move and the screen stays equal to the GDI primary
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <winerror.h>
#include "subsystems/win/win32k/drivers/displays/cdd/present.c"
#include <hostrt.h>

#define W 64
#define H 48

static ULONG Primary[H][W], Front[H][W], Other[H][W];
static RCDD_PDEV Pdev;
static SURFOBJ Screen, Bitmap;
static ULONG MovesSeen, DirtyPixels, AdapterPixels;
static BOOL RejectMoves, RejectAll, EngineFlushes, EngineFails;
static ULONG Seed = 1;

static ULONG
Random(ULONG Limit)
{
    Seed = Seed * 1103515245u + 12345u;
    return (Seed >> 16) % Limit;
}

static VOID
CopyDirty(const RECTL *Rect, ULONG *Pixels)
{
    LONG x, y;

    for (y = max(Rect->top, 0); y < min(Rect->bottom, H); y++)
        for (x = max(Rect->left, 0); x < min(Rect->right, W); x++, ++*Pixels)
            Front[y][x] = Primary[y][x];
}

static VOID
ApplyMove(const DWM_MOVE_RECT *Move)
{
    static ULONG Old[H][W];
    LONG x, y, dx = Move->SourcePoint.x - Move->DestRect.left, dy = Move->SourcePoint.y - Move->DestRect.top;
    const RECTL *Target = &Move->DestRect;
    BOOL Inside = Target->left < Target->right && Target->top < Target->bottom &&
                  Target->left >= 0 && Target->top >= 0 && Target->right <= W && Target->bottom <= H &&
                  Target->left + dx >= 0 && Target->top + dy >= 0 && Target->right + dx <= W && Target->bottom + dy <= H;

    HOST_CHECK_MSG(Inside, "a move to (%d,%d)-(%d,%d) from (%d,%d) is empty or leaves the screen", Target->left, Target->top,
                   Target->right, Target->bottom, Move->SourcePoint.x, Move->SourcePoint.y);
    MovesSeen++;
    if (!Inside)
        return;
    RtlCopyMemory(Old, Front, sizeof(Old));
    for (y = Target->top; y < Target->bottom; y++)
        for (x = Target->left; x < Target->right; x++)
            Front[y][x] = Old[y + dy][x + dx];
}

DWORD APIENTRY
EngDeviceIoControl(HANDLE hDevice, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    PDXGK_PRESENT_DIRTY_RECTS_INPUT Input = In;
    ULONG i;

    *Returned = 0;
    HOST_CHECK(Code == IOCTL_VIDEO_DXGK_PRESENT_DIRTY_RECT);
    HOST_CHECK(InSize == Input->StructSize);
    HOST_CHECK(Input->MoveCount <= DWM_PRESENT_MAX_MOVES);
    HOST_CHECK(Input->MoveCount == 0 || (Input->Flags & DXGK_PRESENT_DIRTY_FLUSH));
    if (RejectAll || (RejectMoves && Input->MoveCount != 0))
        return ERROR_INVALID_PARAMETER;
    if (!(Input->Flags & DXGK_PRESENT_DIRTY_FLUSH))
        return NO_ERROR;
    for (i = 0; i < Input->MoveCount; i++)
        ApplyMove(&Input->Moves[i]);
    for (i = 0; i < Input->RectCount; i++)
        CopyDirty(&Input->Rects[i], &DirtyPixels);
    return NO_ERROR;
}

BOOL
RcddDxgkPresent(PRCDD_PDEV ppdev, const RECTL *prcl, ULONG Count)
{
    ULONG i;

    HOST_CHECK(Count != 0);
    for (i = 0; i < Count; i++)
        CopyDirty(&prcl[i], &AdapterPixels);
    return TRUE;
}

static BOOL
EngineCopy(SURFOBJ *Destination, SURFOBJ *Source, CLIPOBJ *Clip, ULONG Invert, RECTL *Target, POINTL *From)
{
    static ULONG Old[H][W];
    ULONG (*Pixels)[W] = Destination->pvScan0;
    RECTL Flush = *Target;
    LONG x, y;

    RtlCopyMemory(Old, Source->pvScan0, sizeof(Old));
    for (y = max(Target->top, 0); y < min(Target->bottom, H); y++)
        for (x = max(Target->left, 0); x < min(Target->right, W); x++)
        {
            LONG sx = x - Target->left + From->x, sy = y - Target->top + From->y;

            if (sx < 0 || sy < 0 || sx >= W || sy >= H)
                continue;
            if (Clip != NULL && Clip->iDComplexity != DC_TRIVIAL &&
                (x < Clip->rclBounds.left || x >= Clip->rclBounds.right || y < Clip->rclBounds.top || y >= Clip->rclBounds.bottom))
                continue;
            if (Clip != NULL && Clip->iDComplexity == DC_COMPLEX && ((x ^ y) & 1))
                continue;
            Pixels[y][x] = Old[sy][sx] ^ Invert;
        }
    if (EngineFails)
        return FALSE;
    if (EngineFlushes)
        RcddSynchronizeSurface(Destination, &Flush, DSS_FLUSH_EVENT);
    return TRUE;
}

BOOL APIENTRY
EngCopyBits(SURFOBJ *Destination, SURFOBJ *Source, CLIPOBJ *Clip, XLATEOBJ *Xlate, RECTL *Target, POINTL *From)
{
    return EngineCopy(Destination, Source, Clip, Xlate != NULL && !(Xlate->flXlate & XO_TRIVIAL) ? 0x5555 : 0, Target, From);
}

BOOL APIENTRY
EngBitBlt(SURFOBJ *Destination, SURFOBJ *Source, SURFOBJ *Mask, CLIPOBJ *Clip, XLATEOBJ *Xlate, RECTL *Target, POINTL *From,
          POINTL *MaskFrom, BRUSHOBJ *Brush, POINTL *Origin, ROP4 Rop)
{
    return EngineCopy(Destination, Source, Clip, Rop == 0xCCCC ? 0 : 0x5555, Target, From);
}

static VOID
Reset(BOOL Flushes)
{
    ULONG i;

    RtlZeroMemory(&Pdev, sizeof(Pdev));
    Pdev.ScreenWidth = W;
    Pdev.ScreenHeight = H;
    Pdev.ScreenDelta = W * sizeof(ULONG);
    Pdev.BitsPerPixel = 32;
    Pdev.ScreenPtr = Primary;
    Screen.dhpdev = (DHPDEV)&Pdev;
    Screen.pvScan0 = Primary;
    Bitmap.pvScan0 = Other;
    for (i = 0; i < W * H; i++)
    {
        (&Primary[0][0])[i] = (&Front[0][0])[i] = i * 2654435761u;
        (&Other[0][0])[i] = ~i;
    }
    MovesSeen = DirtyPixels = AdapterPixels = 0;
    RejectMoves = RejectAll = EngineFails = FALSE;
    EngineFlushes = Flushes;
}

static VOID
Check(const char *Name, ULONG Moves, ULONG MaxDirty)
{
    RcddSynchronizeSurface(&Screen, NULL, DSS_FLUSH_EVENT);
    HOST_CHECK_MSG(memcmp(Primary, Front, sizeof(Front)) == 0, "%s: the screen differs from the primary", Name);
    HOST_CHECK_MSG(MovesSeen == Moves, "%s: %u move(s), not %u", Name, MovesSeen, Moves);
    HOST_CHECK_MSG(DirtyPixels <= MaxDirty, "%s: %u dirty pixel(s), more than %u", Name, DirtyPixels, MaxDirty);
    HOST_CHECK_MSG(Pdev.PendingRectCount == 0 && !Pdev.MoveActive, "%s: %u rectangle(s) and a move %u left behind", Name,
                   Pdev.PendingRectCount, Pdev.MoveActive);
}

static VOID
Copy(SURFOBJ *Source, CLIPOBJ *Clip, XLATEOBJ *Xlate, LONG l, LONG t, LONG r, LONG b, LONG sx, LONG sy)
{
    RECTL Target = { l, t, r, b };
    POINTL From = { sx, sy };

    HOST_CHECK(RcddCopyBits(&Screen, Source, Clip, Xlate, &Target, &From) == !EngineFails);
}

static VOID
Blt(SURFOBJ *Mask, LONG r, LONG b, LONG sx, LONG sy, ROP4 Rop)
{
    RECTL Target = { 0, 0, r, b };
    POINTL From = { sx, sy };

    HOST_CHECK(RcddBitBlt(&Screen, &Screen, Mask, NULL, NULL, &Target, &From, NULL, NULL, NULL, Rop));
}

static VOID
Erase(LONG l, LONG t, LONG r, LONG b)
{
    RECTL Rect = { l, t, r, b };
    LONG x, y;

    for (y = t; y < b; y++)
        for (x = l; x < r; x++)
            Primary[y][x] = 0xE0E0E0;
    RcddSynchronizeSurface(&Screen, &Rect, DSS_RESERVED);
}

static VOID
NamedCases(BOOL Flushes)
{
    CLIPOBJ Trivial = { .iDComplexity = DC_TRIVIAL };
    CLIPOBJ Rect = { .iDComplexity = DC_RECT, .rclBounds = { 10, 4, 30, 20 } };
    CLIPOBJ Complex = { .iDComplexity = DC_COMPLEX, .rclBounds = { 0, 0, W, H } };
    XLATEOBJ Same = { .flXlate = XO_TRIVIAL }, Change = { 0 };
    ULONG i;

    Reset(Flushes);
    Copy(&Screen, NULL, NULL, 0, 0, 64, 40, 0, 8);
    Check("scroll up", 1, 0);
    Reset(Flushes);
    Copy(&Screen, &Trivial, &Same, 0, 8, 64, 48, 0, 0);
    Check("scroll down", 1, 0);
    Reset(Flushes);
    Blt(NULL, 50, 48, 14, 0, 0xCCCC);
    Check("blit scroll", 1, 0);
    Reset(Flushes);
    Copy(&Screen, &Rect, NULL, 0, 0, 60, 40, 4, 8);
    Check("rectangle clip", 1, 0);
    Reset(Flushes);
    Copy(&Screen, &Rect, NULL, -20, -10, 70, 60, -14, -2);
    Check("overhanging target", 1, 0);
    Reset(Flushes);
    Copy(&Screen, &Complex, NULL, 0, 0, 64, 40, 0, 8);
    Check("complex clip", 0, 64 * 40);
    Reset(Flushes);
    Copy(&Screen, NULL, &Change, 0, 0, 64, 40, 0, 8);
    Check("colour translation", 0, 64 * 40);
    Reset(Flushes);
    Copy(&Bitmap, NULL, NULL, 0, 0, 64, 40, 0, 8);
    Check("other source", 0, 64 * 40);
    Reset(Flushes);
    Copy(&Screen, NULL, NULL, 0, 0, 64, 40, 0, 20);
    Check("source past the screen", 0, 64 * 40);
    Reset(Flushes);
    Copy(&Screen, NULL, NULL, 0, 0, 64, 40, -8, 0);
    Check("source before the screen", 0, 64 * 40);
    Reset(Flushes);
    Blt(NULL, 64, 40, 0, 8, 0x3333);
    Check("other raster operation", 0, 64 * 40);
    Reset(Flushes);
    Blt(&Bitmap, 64, 40, 0, 8, 0xCCCC);
    Check("mask", 0, 64 * 40);

    Reset(Flushes);
    Copy(&Screen, NULL, NULL, 0, 0, 64, 40, 0, 8);
    Copy(&Bitmap, NULL, NULL, 0, 40, 64, 48, 0, 0);
    Check("scroll and exposed strip", 1, 64 * 8);
    Reset(FALSE);
    Copy(&Bitmap, NULL, NULL, 8, 20, 16, 28, 0, 0);
    EngineFlushes = Flushes;
    Copy(&Screen, NULL, NULL, 0, 0, 64, 40, 0, 8);
    Check("pending damage in the source", 1, 64 * 3 + 64);
    Reset(FALSE);
    Copy(&Bitmap, NULL, NULL, 8, 2, 16, 6, 0, 0);
    EngineFlushes = Flushes;
    Copy(&Screen, NULL, NULL, 0, 0, 64, 16, 0, 24);
    Check("pending damage in the target", 1, 32);
    Reset(Flushes);
    Copy(&Screen, NULL, NULL, 0, 0, 64, 40, 0, 8);
    Copy(&Bitmap, NULL, NULL, 8, 8, 24, 24, 0, 0);
    Check("later drawing over source and target", 1, 256);
    Reset(Flushes);
    Erase(10, 20, 20, 30);
    Copy(&Screen, NULL, NULL, 0, 0, 64, 40, 0, 8);
    Check("erased software pointer in the source", 1, 400);
    Reset(Flushes);
    for (i = 0; i < 20; i++)
        Copy(&Screen, NULL, NULL, 0, 0, 64, 47, 0, 1);
    Check("more moves than one present holds", 20, 0);

    Reset(Flushes);
    RejectMoves = TRUE;
    Copy(&Screen, NULL, NULL, 0, 0, 64, 40, 0, 8);
    Check("refused move", 0, 64 * 40);
    Reset(Flushes);
    RejectAll = TRUE;
    Copy(&Screen, NULL, NULL, 0, 0, 64, 40, 0, 8);
    RejectAll = FALSE;
    Check("failed present", 0, 64 * 40);
    Reset(Flushes);
    RejectAll = TRUE;
    Copy(&Screen, NULL, NULL, 0, 0, 64, 40, 0, 8);
    RejectAll = FALSE;
    Copy(&Screen, NULL, NULL, 0, 8, 64, 48, 0, 0);
    Check("move after a failed present", 1, 64 * 48);
    Reset(Flushes);
    EngineFails = TRUE;
    Copy(&Screen, NULL, NULL, 0, 0, 64, 40, 0, 8);
    EngineFails = FALSE;
    Check("copy that fails after it drew", 0, 64 * 40);
    Reset(Flushes);
    Pdev.DxgkAdapter = (struct _RCDD_DXGK_ADAPTER *)&Pdev;
    Copy(&Screen, NULL, NULL, 0, 0, 64, 40, 0, 8);
    Check("adapter interface", 0, 0);
    HOST_CHECK(AdapterPixels == 64 * 40);
}

static VOID
RandomSequence(VOID)
{
    CLIPOBJ Rect = { .iDComplexity = DC_RECT };
    RECTL *Bounds = &Rect.rclBounds;
    ULONG i;

    Reset(FALSE);
    for (i = 0; i < 12; i++)
    {
        LONG l = (LONG)Random(80) - 8, t = (LONG)Random(60) - 6, w = 1 + Random(50), h = 1 + Random(40);
        LONG sx = (LONG)Random(80) - 8, sy = (LONG)Random(60) - 6;
        SURFOBJ *Source = Random(3) != 0 ? &Screen : &Bitmap;
        CLIPOBJ *Clip = Random(2) != 0 ? &Rect : NULL;

        EngineFlushes = Random(2);
        RejectMoves = Random(8) == 0;
        RejectAll = Random(8) == 0;
        Bounds->left = Random(W - 1);
        Bounds->top = Random(H - 1);
        Bounds->right = Bounds->left + 1 + Random(W - Bounds->left);
        Bounds->bottom = Bounds->top + 1 + Random(H - Bounds->top);
        if (Random(6) == 0)
            Erase(Bounds->left, Bounds->top, Bounds->right, Bounds->bottom);
        Copy(Source, Clip, NULL, l, t, l + w, t + h, sx, sy);
    }
    RejectMoves = RejectAll = FALSE;
    Check("random sequence", MovesSeen, MAXULONG);
}

int
main(void)
{
    ULONG Round;

    NamedCases(FALSE);
    NamedCases(TRUE);
    for (Round = 0; Round < 2000 && HostCheckFailures < 20; Round++)
        RandomSequence();
    return HOST_CHECK_DONE();
}
