/*
 * PROJECT:     LiberNT GDI+
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which scaled pictures are offered to the display driver, and how they are placed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _GDIPLUS_DRIVERSCALE_H
#define _GDIPLUS_DRIVERSCALE_H

#define DRIVER_SCALE_PAUSE 63

struct driver_axis
{
    INT src_start, src_count;
    INT dst_start, dst_count;
    INT core_start, core_end;
    INT clip_start, clip_end;
};

#define DRIVER_EDGES 8

struct driver_edge
{
    RECT area;
    BOOL solid;
};

UINT driver_scale_edges(const RECT *area, const RECT *solid, const RECT *core, struct driver_edge *edges);
BOOL driver_scale_axis(INT src_start, INT src_count, INT dst_start, INT dst_count, INT first, INT last,
    BOOL half_pixel, BOOL opaque, struct driver_axis *axis);
UINT driver_scale_kind(BOOL screen, BOOL blend, INT src_width, INT src_height,
    INT dst_width, INT dst_height, INT visible_width, INT visible_height);
BOOL driver_scale_smoothed(const ARGB *row, INT count);
BOOL driver_scale_wanted(UINT kind);
void driver_scale_done(UINT kind, BOOL accepted);

#endif
