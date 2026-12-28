/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The areas of a device surface that are known to have one color are never wrong, whatever is drawn, and
 *              are still known below the text of a usual window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/clip.c"
#include "subsystems/win/win32k/gdi/eng/solid.c"
#include "subsystems/win/win32k/gdi/eng/sort.c"
#include "subsystems/win/win32k/gdi/ntgdi/rect.c"
#include "subsystems/win/win32k/gdi/ntgdi/dclife.c"
#include <hostrt.h>

#define W 90
#define H 70
#define NOISE 0x80000000

LONG giUniqueSurface = 100;
INT gcountPWO;
DIB_FUNCTIONS DibFunctionsForBitmapFormat[BMF_8RLE + 1];

static ULONG Pixels[H][W], Copy[H][W];
static SURFACE Screen, Temporary;
static PDEVOBJ Device;
static struct _ENGDIRECTDRAW DirectDraw;
static DC Context;
static DC_ATTR Attributes;
static BRUSH Pen;
static ULONG Seed = 1;

BOOLEAN DEVBMP_bIsDriverBitmap(PSURFACE Surface) { return FALSE; }

static ULONG Random(ULONG Below)
{
    Seed = Seed * 1103515245 + 12345;
    return ((Seed >> 12) & 0xFFFF) % Below;
}

static BOOLEAN ColorFill(SURFOBJ *pso, RECTL *prcl, ULONG Color)
{
    LONG x, y;

    HOST_CHECK_MSG(pso == &Temporary.SurfObj && prcl->left >= 0 && prcl->top >= 0 && prcl->right <= pso->sizlBitmap.cx &&
                   prcl->bottom <= pso->sizlBitmap.cy, "a fill outside of the copy");
    for (y = prcl->top; y < prcl->bottom; y++)
    {
        for (x = prcl->left; x < prcl->right; x++)
            Copy[y][x] = Color;
    }
    return TRUE;
}

static BOOL In(const RECTL *prcl, LONG x, LONG y)
{
    return x >= prcl->left && x < prcl->right && y >= prcl->top && y < prcl->bottom;
}

static BOOL Inside(XCLIPOBJ *Clip, LONG x, LONG y)
{
    ULONG i;

    if (!Clip || Clip->iDComplexity == DC_TRIVIAL)
        return TRUE;
    if (!In(&Clip->rclBounds, x, y))
        return FALSE;
    for (i = 0; i < Clip->RectCount && Clip->iDComplexity == DC_COMPLEX; i++)
    {
        if (In(&Clip->Rects[i], x, y))
            return TRUE;
    }
    return Clip->iDComplexity != DC_COMPLEX;
}

static VOID Paint(XCLIPOBJ *Clip, const RECTL *prcl, ULONG Color)
{
    LONG x, y;

    for (y = 0; y < H; y++)
    {
        for (x = 0; x < W; x++)
        {
            if (In(prcl, x, y) && Inside(Clip, x, y))
                Pixels[y][x] = Color == NOISE ? NOISE | Random(0x10000) : Color;
        }
    }
}

static VOID Reset(VOID)
{
    SOLID_vCleanup(&Screen);
    RtlZeroMemory(&Screen, sizeof(Screen));
    Screen.SurfObj.iType = STYPE_DEVICE;
    Screen.SurfObj.iBitmapFormat = BMF_32BPP;
    Screen.SurfObj.sizlBitmap.cx = W;
    Screen.SurfObj.sizlBitmap.cy = H;
    Screen.SurfObj.hdev = (HDEV)&Device;
    Paint(NULL, &(RECTL){ 0, 0, W, H }, NOISE);
}

static ULONG Ask(XCLIPOBJ *Clip, const RECTL *prcl, const char *When)
{
    RECTL Unknown = { 0, 0, 0, 0 };
    ULONG Missing = 0, Wrong = 0;
    LONG x, y;
    BOOL Known;

    memset(Copy, 0xEE, sizeof(Copy));
    Temporary.SurfObj.iBitmapFormat = BMF_32BPP;
    Temporary.SurfObj.sizlBitmap.cx = prcl->right - prcl->left;
    Temporary.SurfObj.sizlBitmap.cy = prcl->bottom - prcl->top;
    Known = SOLID_bFillKnown(&Screen, (CLIPOBJ *)Clip, prcl, &Temporary.SurfObj, &Unknown);
    if (!Known)
    {
        HOST_CHECK_MSG(Unknown.left >= prcl->left && Unknown.top >= prcl->top && Unknown.right <= prcl->right &&
                       Unknown.bottom <= prcl->bottom && Unknown.left < Unknown.right && Unknown.top < Unknown.bottom,
                       "%s: the unknown part is not in the area", When);
    }
    for (y = max(prcl->top, 0); y < min(prcl->bottom, H); y++)
    {
        for (x = max(prcl->left, 0); x < min(prcl->right, W); x++)
        {
            if (!Inside(Clip, x, y))
                continue;
            if (!Known && In(&Unknown, x, y))
                Missing++;
            else if (Copy[y - prcl->top][x - prcl->left] != Pixels[y][x])
                Wrong++;
        }
    }
    HOST_CHECK_MSG(Wrong == 0, "%s: %u pixels have another color than the one that is known", When, Wrong);
    return Missing;
}

static RECTL Somewhere(LONG Most)
{
    RECTL rcl;

    rcl.left = (LONG)Random(W + 10) - 5;
    rcl.top = (LONG)Random(H + 10) - 5;
    rcl.right = rcl.left + 1 + Random(Most);
    rcl.bottom = rcl.top + 1 + Random(Most);
    return rcl;
}

static VOID MakeClip(XCLIPOBJ *Clip, RECTL *Rects)
{
    ULONG i;

    RtlZeroMemory(Clip, sizeof(*Clip));
    Clip->iDirection = CD_ANY;
    Clip->Rects = Rects;
    Clip->iDComplexity = Random(3) ? DC_COMPLEX : DC_RECT;
    Clip->RectCount = Clip->iDComplexity == DC_COMPLEX ? 2 + Random(5) : 1;
    for (i = 0; i < Clip->RectCount; i++)
    {
        Rects[i].top = i * 12;
        Rects[i].bottom = Rects[i].top + 4 + Random(9);
        Rects[i].left = Random(40);
        Rects[i].right = Rects[i].left + 1 + Random(W - Rects[i].left);
        if (i == 0)
            Clip->rclBounds = Rects[i];
        Clip->rclBounds.left = min(Clip->rclBounds.left, Rects[i].left);
        Clip->rclBounds.right = max(Clip->rclBounds.right, Rects[i].right);
        Clip->rclBounds.bottom = Rects[i].bottom;
    }
}

static VOID TestAnyDrawing(VOID)
{
    RECTL Rects[8], rcl;
    XCLIPOBJ xco, *Clip;
    ULONG Round, Step, Color, Asked = 0, Known = 0;

    for (Round = 0; Round < 300; Round++)
    {
        Reset();
        for (Step = 0; Step < 60; Step++)
        {
            MakeClip(&xco, Rects);
            Clip = Random(2) ? &xco : NULL;
            rcl = Somewhere(Random(3) ? 25 : 90);
            switch (Random(8))
            {
                case 0: case 1: case 2: case 3:
                    Color = Random(4);
                    Paint(Clip, &rcl, Color);
                    SOLID_vFill(&Screen, (CLIPOBJ *)Clip, &rcl, Color);
                    break;
                case 4: case 5: case 6:
                    Paint(Clip, &rcl, NOISE);
                    SOLID_vForget(&Screen, &rcl);
                    break;
                default:
                    if (Random(10) == 0)
                    {
                        Paint(NULL, &(RECTL){ 0, 0, W, H }, NOISE);
                        if (Random(2))
                            SOLID_vForgetAll();
                        else
                            SURFACE_vMarkChanged(&Screen);
                    }
                    break;
            }
            MakeClip(&xco, Rects);
            rcl = Somewhere(30);
            Asked++;
            Known += Ask(Random(2) ? &xco : NULL, &rcl, "any drawing") == 0;
        }
    }
    HOST_CHECK_MSG(Known > Asked / 10, "%u of %u areas are known", Known, Asked);
}

static VOID TestLines(VOID)
{
    static const RECTL Window = { 2, 3, 88, 68 };
    RECTL Text;
    ULONG Line, Missing = 0;

    Reset();
    Paint(NULL, &Window, 5);
    SOLID_vFill(&Screen, NULL, &Window, 5);
    for (Line = 0; Line < 6; Line++)
    {
        Text.left = 6 + Line % 3;
        Text.top = 5 + Line * 10;
        Text.right = 40 + Line * 7;
        Text.bottom = Text.top + 9;
        Missing += Ask(NULL, &Text, "lines of text");
        Paint(NULL, &Text, NOISE);
        SOLID_vForget(&Screen, &Text);
    }
    HOST_CHECK_MSG(Missing == 0, "the background of %u pixels of text is not known", Missing);
    HOST_CHECK_MSG(Ask(NULL, &Text, "drawn text") != 0, "drawn text is taken for a plain area");

    Text = (RECTL){ 0, 65, 20, 68 };
    HOST_CHECK_MSG(Ask(NULL, &Text, "an edge") == 2 * 3, "only the part outside of the window is not known");
}

static VOID TestStrangers(VOID)
{
    static const RECTL Window = { 0, 0, 50, 50 };
    static const struct { const char *Name; USHORT Type; ULONG Format; FLONG Flags, DeviceFlags; INT Windows; BOOL DirectDraw; }
    Cases[] =
    {
        { "a bitmap in memory", STYPE_BITMAP, BMF_32BPP },
        { "a palette", STYPE_DEVICE, BMF_8BPP },
        { "a redirected window", STYPE_DEVICE, BMF_32BPP, REDIRECTION_SURFACE },
        { "several displays", STYPE_DEVICE, BMF_32BPP, 0, PDEV_META_DEVICE },
        { "a window the driver draws in", STYPE_DEVICE, BMF_32BPP, 0, 0, 1 },
        { "DirectDraw", STYPE_DEVICE, BMF_32BPP, 0, 0, 0, TRUE },
    };
    ULONG i, Before;

    Device.pDirectDraw = &DirectDraw;
    for (i = 0; i < _countof(Cases); i++)
    for (Before = 0; Before < 2; Before++)
    {
        Reset();
        if (Before)
            SOLID_vFill(&Screen, NULL, &Window, 1);
        Screen.SurfObj.iType = Cases[i].Type;
        Screen.SurfObj.iBitmapFormat = Cases[i].Format;
        Screen.flags = Cases[i].Flags;
        Device.flFlags = Cases[i].DeviceFlags;
        DirectDraw.cUsers = Cases[i].DirectDraw;
        gcountPWO = Cases[i].Windows;
        if (!Before)
            SOLID_vFill(&Screen, NULL, &Window, 1);
        HOST_CHECK_MSG(Ask(NULL, &Window, Cases[i].Name) == 50 * 50, "%s: others may have drawn there", Cases[i].Name);
        Device.flFlags = 0;
        DirectDraw.cUsers = 0;
        gcountPWO = 0;
    }
    Reset();
    HostPoolFailAfter = 0;
    SOLID_vFill(&Screen, NULL, &Window, 1);
    HostPoolFailAfter = -1;
    HOST_CHECK_MSG(Ask(NULL, &Window, "no memory") == 50 * 50, "nothing is known without memory");
}

static VOID TestContext(VOID)
{
    static const RECTL Window = { 0, 0, 80, 60 }, Beside = { 41, 10, 60, 20 }, Below = { 10, 10, 40, 20 };
    static const RECT Drawn = { 10, 10, 40, 20 }, Mirrored = { 40, 20, 10, 10 }, Line = { 10, 15, 40, 15 };
    ULONG Case;

    Context.dctype = DCTYPE_MEMORY;
    Context.pdcattr = &Attributes;
    Attributes.iMapMode = MM_TEXT;
    Attributes.iGraphicsMode = GM_COMPATIBLE;
    Context.dclevel.pSurface = &Screen;
    Context.dclevel.pbrLine = &Pen;
    Context.erclClip = (RECTL){ 0, 0, 70, 50 };
    for (Case = 0; Case < 6; Case++)
    {
        Reset();
        Paint(NULL, &Window, 7);
        SOLID_vFill(&Screen, NULL, &Window, 7);
        Pen.lWidth = Case == 4 ? 9 : 1;
        switch (Case)
        {
            case 0: DC_vPrepareDCsForBlit(&Context, &Drawn, NULL, NULL); break;
            case 1: DC_vPrepareDCsForBlit(&Context, &Mirrored, NULL, NULL); break;
            case 2: DC_vPrepareDCsForBlit(&Context, NULL, NULL, NULL); break;
            case 3: case 4:
                DC_vPrepareDCsForBlit(&Context, &Line, NULL, NULL);
                DC_vForgetOutline(&Context, &Line);
                break;
            default: DC_vPrepareDCForText(&Context); break;
        }
        DC_vFinishBlit(&Context, NULL);
        HOST_CHECK_MSG((Ask(NULL, &Beside, "a drawing") != 0) == (Case == 2 || Case == 4),
                       "case %u: what is known beside a drawing", Case);
        HOST_CHECK_MSG((Ask(NULL, &Below, "a drawing") == 0) == (Case == 5), "case %u: what is known below a drawing", Case);
        HOST_CHECK_MSG(Ask(NULL, &(RECTL){ 72, 0, 80, 60 }, "a drawing") == 0, "case %u: a drawing leaves its clipping", Case);
    }
}

int main(void)
{
    ULONG f;

    for (f = 0; f < _countof(DibFunctionsForBitmapFormat); f++)
        DibFunctionsForBitmapFormat[f].DIB_ColorFill = ColorFill;
    TestAnyDrawing();
    TestLines();
    TestStrangers();
    TestContext();
    SOLID_vCleanup(&Screen);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "memory is left");
    return HOST_CHECK_DONE();
}
