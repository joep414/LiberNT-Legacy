/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A refused stretch pauses only offers of its kind, and a driver's picture lies where GDI+ puts it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/gdiplus/driverscale.c"
#include <hostcheck.h>
#include <math.h>

static UINT
CountOffers(UINT Kind, UINT Draws, BOOL Accepted)
{
    UINT Offers = 0;

    while (Draws--)
    {
        if (!driver_scale_wanted(Kind))
            continue;
        driver_scale_done(Kind, Accepted);
        Offers++;
    }
    return Offers;
}

static void
TestMemory(void)
{
    UINT Double = driver_scale_kind(TRUE, FALSE, 400, 300, 800, 600, 800, 600);
    UINT Fourfold = driver_scale_kind(TRUE, FALSE, 200, 150, 800, 600, 800, 600);
    UINT Smaller = driver_scale_kind(TRUE, FALSE, 1600, 1200, 800, 600, 800, 600);
    UINT Blend = driver_scale_kind(TRUE, TRUE, 400, 300, 800, 600, 800, 600);
    UINT Icon = driver_scale_kind(TRUE, FALSE, 16, 16, 32, 32, 32, 32);
    UINT Clipped = driver_scale_kind(TRUE, FALSE, 400, 300, 800, 600, 20, 600);
    UINT Memory = driver_scale_kind(FALSE, FALSE, 400, 300, 800, 600, 800, 600);

    HOST_CHECK(CountOffers(Fourfold, 200, TRUE) == 200);
    HOST_CHECK_MSG(CountOffers(Smaller, 1, FALSE) == 1, "the first shrink is not offered");
    HOST_CHECK_MSG(CountOffers(Smaller, DRIVER_SCALE_PAUSE, FALSE) == 0, "a refused shrink is offered again at once");
    HOST_CHECK_MSG(CountOffers(Smaller, 1, TRUE) == 1, "a refused shrink is never offered again");
    HOST_CHECK_MSG(CountOffers(Smaller, 200, TRUE) == 200, "an accepted offer does not end the pause");

    HOST_CHECK(CountOffers(Double, 640, FALSE) == 10);
    HOST_CHECK(driver_scale_wanted(Double));
    driver_scale_done(Double, FALSE);
    HOST_CHECK_MSG(driver_scale_wanted(Fourfold), "a refused doubling pauses larger pictures");
    HOST_CHECK_MSG(driver_scale_wanted(Smaller), "a refused doubling pauses shrinks");
    HOST_CHECK_MSG(driver_scale_wanted(Blend), "a refused doubling pauses transparent pictures");
    HOST_CHECK_MSG(driver_scale_wanted(Icon), "a refused doubling pauses icons");
    HOST_CHECK_MSG(driver_scale_wanted(Memory), "a refused doubling pauses memory bitmaps");
    HOST_CHECK_MSG(Clipped == Icon, "a mostly hidden picture counts as a large one");
}

static void
TestKinds(void)
{
    static const INT Sizes[] = {1, 2, 3, 100, 1000, 32767};
    UINT s, d, Flags, Kind;

    for (s = 0; s < ARRAYSIZE(Sizes); s++)
        for (d = 0; d < ARRAYSIZE(Sizes); d++)
            for (Flags = 0; Flags < 4; Flags++)
            {
                Kind = driver_scale_kind(Flags & 1, Flags >> 1, Sizes[s], Sizes[s], Sizes[d], Sizes[d], Sizes[d], Sizes[d]);
                HOST_CHECK_MSG(Kind < ARRAYSIZE(pauses), "%d to %d: kind %u", Sizes[s], Sizes[d], Kind);
            }
    HOST_CHECK(driver_scale_kind(TRUE, FALSE, 100, 100, 142, 142, 142, 142) ==
               driver_scale_kind(TRUE, FALSE, 100, 100, 160, 160, 160, 160));
    HOST_CHECK(driver_scale_kind(TRUE, FALSE, 100, 100, 141, 141, 141, 141) !=
               driver_scale_kind(TRUE, FALSE, 100, 100, 142, 142, 142, 142));
}

static void
CheckAxis(INT Source, INT Target, BOOL Half, BOOL Opaque, INT First, INT Last, struct driver_axis Expected)
{
    struct driver_axis Axis = {-1, -1, -1, -1, -1, -1, -1, -1};

    HOST_CHECK(driver_scale_axis(0, Source, 0, Target, First, Last, Half, Opaque, &Axis));
    HOST_CHECK_MSG(!memcmp(&Axis, &Expected, sizeof(Axis)), "%d to %d, %d to %d: %d+%d at %d+%d, core %d to %d, drawn %d to %d",
                   Source, Target, First, Last, Axis.src_start, Axis.src_count, Axis.dst_start, Axis.dst_count,
                   Axis.core_start, Axis.core_end, Axis.clip_start, Axis.clip_end);
}

static void
CheckPlace(INT Start, INT Source, INT Left, INT Target, INT First, INT Last, BOOL Half, BOOL Opaque)
{
    DOUBLE Offset = Half ? 0.5 : 0, Step = (DOUBLE)Source / Target, Wanted, Drawn;
    struct driver_axis Axis;
    INT Pixel;

    if (!driver_scale_axis(Start, Source, Left, Target, First, Last, Half, Opaque, &Axis))
        return;
    HOST_CHECK(Axis.src_start >= Start && Axis.src_count >= 1 && Axis.src_start + Axis.src_count <= Start + Source);
    HOST_CHECK(Axis.core_start >= First && Axis.core_end <= Last && Axis.core_start < Axis.core_end);
    HOST_CHECK(Axis.core_start >= Axis.dst_start && Axis.core_end <= Axis.dst_start + Axis.dst_count);
    HOST_CHECK(Axis.core_start - First + Last - Axis.core_end <= (Last - First) / 4);
    HOST_CHECK(Axis.clip_start >= First && Axis.clip_start <= Axis.core_start);
    HOST_CHECK(Axis.clip_end <= Last && Axis.clip_end >= Axis.core_end);
    HOST_CHECK(Axis.clip_start >= Axis.dst_start && Axis.clip_end <= Axis.dst_start + Axis.dst_count);
    HOST_CHECK(Opaque || (Axis.clip_start == Axis.core_start && Axis.clip_end == Axis.core_end));
    if (Step < 1 && Opaque)
    {
        DOUBLE Lost = (Axis.clip_start - Axis.dst_start) * Step;
        DOUBLE LostEnd = (Axis.dst_start + Axis.dst_count - Axis.clip_end) * Step;

        HOST_CHECK_MSG((Axis.core_start + 0.5 - Axis.dst_start) * Step >= floor(Lost + 0.5) + 0.45,
                       "%d to %d half %d, from %d: the driver's dark edge stays visible", Source, Target, Half, First);
        HOST_CHECK_MSG((Axis.dst_start + Axis.dst_count - Axis.core_end + 0.5) * Step >= floor(LostEnd + 0.5) + 0.45,
                       "%d to %d half %d, up to %d: the driver's dark edge stays visible", Source, Target, Half, Last);
        HOST_CHECK_MSG((Axis.clip_start - Left + Offset) * Step - Offset >= -1e-9 &&
                       (Axis.clip_end - 1 - Left + Offset) * Step - Offset <= Source - 1 + 1e-9,
                       "%d to %d half %d: the driver covers what shows through the faded edge", Source, Target, Half);
    }
    for (Pixel = Axis.core_start; Pixel < Axis.core_end; Pixel++)
    {
        Wanted = Start + (Pixel - Left + Offset) * Step - Offset;
        Drawn = Axis.src_start + (Pixel - Axis.dst_start + 0.5) * Axis.src_count / Axis.dst_count - 0.5;
        if (Step < 1)
        {
            HOST_CHECK_MSG(Wanted >= Start - 1e-9 && Wanted <= Start + Source - 1 + 1e-9,
                           "%d to %d half %d: a faded pixel is left to the driver", Source, Target, Half);
            HOST_CHECK_MSG(Drawn >= Axis.src_start && Drawn <= Axis.src_start + Axis.src_count - 1,
                           "%d to %d half %d: the driver has to guess what lies outside its picture", Source, Target, Half);
            HOST_CHECK_MSG(fabs(Wanted - Drawn) <= Step * 0.51, "%d to %d half %d, pixel %d: drawn %f, not %f",
                           Source, Target, Half, Pixel, Drawn, Wanted);
        }
    }
}

static void
CheckEdges(RECT Area, RECT Solid, RECT Core)
{
    static BYTE Drawn[60][60];
    struct driver_edge Edges[DRIVER_EDGES];
    UINT Count = driver_scale_edges(&Area, &Solid, &Core, Edges), i;
    INT x, y;
    BOOL IsCore, IsSolid;

    HOST_CHECK(Count <= DRIVER_EDGES);
    memset(Drawn, 0, sizeof(Drawn));
    for (i = 0; i < Count; i++)
    {
        HOST_CHECK(Edges[i].area.left < Edges[i].area.right && Edges[i].area.top < Edges[i].area.bottom);
        for (y = Edges[i].area.top; y < Edges[i].area.bottom; y++)
            for (x = Edges[i].area.left; x < Edges[i].area.right; x++)
                Drawn[y][x] += Edges[i].solid ? 1 : 16;
    }
    for (y = Area.top; y < Area.bottom; y++)
        for (x = Area.left; x < Area.right; x++)
        {
            IsCore = x >= Core.left && x < Core.right && y >= Core.top && y < Core.bottom;
            IsSolid = x >= Solid.left && x < Solid.right && y >= Solid.top && y < Solid.bottom;
            HOST_CHECK_MSG(Drawn[y][x] == (IsCore ? 0 : IsSolid ? 1 : 16), "pixel %d,%d is drawn %u time(s) as solid and %u blended",
                           x, y, Drawn[y][x] & 15, Drawn[y][x] >> 4);
        }
}

static void
TestSmoothed(void)
{
    static const ARGB Smooth[] = {0xFF000000, 0xFF000000, 0xFF404040, 0xFFBFBFBF, 0xFFFFFFFF, 0xFFFFFFFF};
    static const ARGB Repeated[] = {0xFF000000, 0xFF000000, 0xFF000000, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
    static const ARGB Rounded[] = {0x00000000, 0x00000000, 0x00080808, 0x00F8F8F8, 0x00F8FCF8, 0x00F8FCF8};
    static const ARGB Untouched[6];

    HOST_CHECK(driver_scale_smoothed(Smooth, 6));
    HOST_CHECK_MSG(!driver_scale_smoothed(Repeated, 6), "repeated pixels count as smooth");
    HOST_CHECK_MSG(!driver_scale_smoothed(Rounded, 6), "the rounding of 16 bit colours counts as smooth");
    HOST_CHECK(!driver_scale_smoothed(Untouched, 6));
}

static void
TestEdges(void)
{
    CheckEdges((RECT){0, 0, 60, 50}, (RECT){0, 0, 57, 47}, (RECT){3, 3, 50, 40});
    CheckEdges((RECT){0, 0, 60, 50}, (RECT){2, 2, 58, 48}, (RECT){8, 8, 52, 42});
    CheckEdges((RECT){0, 0, 60, 50}, (RECT){3, 3, 50, 40}, (RECT){3, 3, 50, 40});
    CheckEdges((RECT){0, 0, 60, 50}, (RECT){0, 0, 60, 50}, (RECT){4, 0, 56, 50});
    CheckEdges((RECT){5, 6, 60, 50}, (RECT){5, 6, 60, 50}, (RECT){5, 6, 60, 50});
}

static void
TestPlace(void)
{
    struct driver_axis Axis;
    INT Source, Target, Half;

    CheckAxis(200, 800, FALSE, TRUE, 0, 800, (struct driver_axis){0, 200, -1, 800, 3, 791, 0, 797});
    CheckAxis(200, 800, FALSE, FALSE, 0, 800, (struct driver_axis){0, 200, -1, 800, 3, 795, 3, 795});
    CheckAxis(200, 800, TRUE, TRUE, 0, 800, (struct driver_axis){0, 200, 0, 800, 8, 792, 2, 798});
    CheckAxis(200, 800, TRUE, FALSE, 0, 800, (struct driver_axis){0, 200, 0, 800, 4, 796, 4, 796});
    CheckAxis(200, 800, TRUE, TRUE, 400, 480, (struct driver_axis){100, 20, 400, 80, 404, 476, 400, 480});
    CheckAxis(200, 800, TRUE, FALSE, 400, 480, (struct driver_axis){99, 22, 396, 88, 400, 480, 400, 480});
    CheckAxis(200, 800, TRUE, TRUE, 401, 480, (struct driver_axis){100, 20, 400, 80, 404, 476, 401, 480});
    CheckAxis(200, 800, TRUE, TRUE, 402, 480, (struct driver_axis){100, 20, 400, 80, 408, 476, 402, 480});
    CheckAxis(1600, 800, FALSE, TRUE, 0, 800, (struct driver_axis){0, 1600, 0, 800, 0, 800, 0, 800});
    CheckAxis(1600, 800, TRUE, TRUE, 100, 300, (struct driver_axis){0, 1600, 0, 800, 100, 300, 100, 300});
    CheckAxis(800, 800, FALSE, TRUE, 0, 800, (struct driver_axis){0, 800, 0, 800, 0, 800, 0, 800});
    HOST_CHECK_MSG(!driver_scale_axis(0, 2, 0, 800, 0, 800, FALSE, TRUE, &Axis), "two pixels are nearly all edge");
    HOST_CHECK_MSG(!driver_scale_axis(0, 1, 0, 5, 0, 5, TRUE, FALSE, &Axis), "one pixel is all edge");
    HOST_CHECK(driver_scale_axis(0, 20000, -32000, 64000, 0, 800, FALSE, FALSE, &Axis));

    for (Source = 1; Source < 300; Source += 7)
        for (Target = 1; Target < 900; Target += 5)
            for (Half = 0; Half < 4; Half++)
            {
                CheckPlace(0, Source, 0, Target, 0, Target, Half & 1, Half >> 1);
                CheckPlace(9, Source, -31, Target, Target / 3 - 31, Target * 4 / 5 - 31, Half & 1, Half >> 1);
            }
}

int main(void)
{
    TestMemory();
    TestKinds();
    TestPlace();
    TestEdges();
    TestSmoothed();
    return HOST_CHECK_DONE();
}
