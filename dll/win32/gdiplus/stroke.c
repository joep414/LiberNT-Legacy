/*
 * PROJECT:     LiberNT GDI+
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Outlines of lines drawn with a thin pen
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <limits.h>
#include <stdlib.h>

#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "objbase.h"
#include "gdiplus.h"
#include "gdiplus_private.h"
#include "coverage.h"

#define UNIT CURVE_POINT_SCALE
#define HALF (UNIT / 2)

static LONGLONG floor_divide(LONGLONG numerator, LONGLONG divisor)
{
    LONGLONG quotient = numerator / divisor;

    assert(divisor > 0);
    return quotient - (quotient * divisor > numerator);
}

static BOOL add_polygon(GpPath *stroke, const POINT *points, INT count)
{
    INT i, first = stroke->pathdata.Count;

    if (count > INT_MAX / 4 - first || !lengthen_path(stroke, count))
        return FALSE;
    for (i = 0; i < count; i++)
    {
        stroke->pathdata.Points[first + i].X = (REAL)points[i].x / UNIT;
        stroke->pathdata.Points[first + i].Y = (REAL)points[i].y / UNIT;
        stroke->pathdata.Types[first + i] = i ? PathPointTypeLine : PathPointTypeStart;
    }
    stroke->pathdata.Types[first + count - 1] |= PathPointTypeCloseSubpath;
    stroke->pathdata.Count += count;
    return TRUE;
}

/* The hull of two diamonds, one pixel wide and high, around the ends of the line. */
static BOOL add_line_hull(GpPath *stroke, POINT from, POINT to)
{
    POINT hull[6];
    INT i, dx = to.x - from.x, dy = to.y - from.y;
    BOOL steep = abs(dy) > abs(dx);
    INT ahead = (steep ? dy : dx) >= 0 ? HALF : -HALF;

    for (i = 0; i < 6; i++)
        hull[i] = i >= 2 && i <= 4 ? to : from;
    if (steep)
    {
        hull[0].y -= ahead;
        hull[1].x += ahead;
        hull[2].x += ahead;
        hull[3].y += ahead;
        hull[4].x -= ahead;
        hull[5].x -= ahead;
    }
    else
    {
        hull[0].x -= ahead;
        hull[1].y -= ahead;
        hull[2].y -= ahead;
        hull[3].x += ahead;
        hull[4].y += ahead;
        hull[5].y += ahead;
    }
    return add_polygon(stroke, hull, 6);
}

static BOOL add_run(GpPath *stroke, BOOL steep, INT first, INT last, INT row)
{
    POINT box[4];
    INT i;

    assert(first <= last);
    for (i = 0; i < 4; i++)
    {
        INT along = (i == 1 || i == 2 ? last + 1 : first) * UNIT, across = (i >= 2 ? row + 1 : row) * UNIT;

        box[steep ? 3 - i : i].x = steep ? across : along;
        box[steep ? 3 - i : i].y = steep ? along : across;
    }
    return add_polygon(stroke, box, 4);
}

/* The first pixel of a line that starts at the point: the nearest one if the line reaches its center or if the point is
 * inside its diamond. */
static INT first_pixel(POINT point, INT direction)
{
    INT pixel = (INT)floor_divide((LONGLONG)point.x + (direction > 0 ? HALF - 1 : HALF), UNIT);
    INT beyond = (point.x - pixel * UNIT) * direction;
    INT row = (INT)floor_divide((LONGLONG)point.y + HALF - 1, UNIT);
    INT across = abs(point.y - row * UNIT);

    if (beyond <= 0 || beyond + across < HALF || (direction > 0 && beyond == HALF && !across))
        return pixel;
    return pixel + direction;
}

/* The pixels Windows 11 draws without antialiasing for a line: one in each column, or in each row if it is steep. A dash
 * leaves out the first pixel of a line that would continue it. */
static BOOL add_line_pixels(GpPath *stroke, POINT from, POINT to, BOOL dash, const RECT *clip)
{
    BOOL steep = abs(to.y - from.y) >= abs(to.x - from.x);
    INT low = steep ? clip->top : clip->left, high = steep ? clip->bottom : clip->right;
    INT low_row = steep ? clip->left : clip->top, high_row = steep ? clip->right : clip->bottom;
    INT first, last, start, end, row, column, run_start, run_row;
    LONGLONG dx, dy, y, error, total;

    if (steep)
    {
        POINT swap = from;

        from.x = from.y;
        from.y = swap.x;
        swap = to;
        to.x = swap.y;
        to.y = swap.x;
    }
    if (from.x <= to.x)
    {
        start = first_pixel(from, 1);
        end = dash ? first_pixel(to, 1) - 1 : first_pixel(to, -1);
    }
    else
    {
        POINT swap = from;

        start = dash ? first_pixel(to, -1) + 1 : first_pixel(to, 1);
        end = first_pixel(from, -1);
        from = to;
        to = swap;
    }
    dx = (LONGLONG)to.x - from.x;
    dy = (LONGLONG)to.y - from.y;
    assert(dx > 0 && dy <= dx && dy >= -dx);

    first = max(start, low);
    last = min(end, high - 1);
    if (first > last)
        return TRUE;

    y = from.y + floor_divide(((LONGLONG)start * UNIT - from.x) * dy, dx);
    row = (INT)floor_divide(y + HALF - 1, UNIT);
    error = y + HALF - (LONGLONG)row * UNIT;
    assert(error > 0 && error <= UNIT);
    if (dy >= 0)
        error = (error * dx + UNIT / 2) / UNIT;
    else
        error = dx - ((UNIT - error) * dx + UNIT / 2) / UNIT;

    if (first > start)
    {
        total = error + (LONGLONG)(first - start) * dy;
        y = floor_divide(dy >= 0 ? total - 1 : total, dx);
        row += (INT)y;
        error = total - y * dx;
    }

    run_start = first;
    run_row = row;
    for (column = first + 1; column <= last; column++)
    {
        if (!dy)
            break;
        error += dy;
        if (dy > 0 && error > dx)
        {
            error -= dx;
            row++;
        }
        else if (dy < 0 && error < 0)
        {
            error += dx;
            row--;
        }
        assert(error >= 0 && error <= dx);
        if (row != run_row)
        {
            if (run_row >= low_row && run_row < high_row && !add_run(stroke, steep, run_start, column - 1, run_row))
                return FALSE;
            run_start = column;
            run_row = row;
        }
    }
    return run_row < low_row || run_row >= high_row || add_run(stroke, steep, run_start, last, run_row);
}

/* Windows 11 ignores the width, the joins and the caps of a pen of up to 1.5 pixels. */
GpStatus stroke_thin_lines(const GpPath *flat, enum thin_stroke kind, const RECT *clip, GpPath *stroke)
{
    POINT start = {0, 0}, current = {0, 0}, next;
    INT i;

    assert(flat && clip && stroke && flat != stroke);

    for (i = 0; i < flat->pathdata.Count; i++)
    {
        BYTE type = flat->pathdata.Types[i];
        INT parts;

        assert((type & PathPointTypePathTypeMask) != PathPointTypeBezier);
        next = curve_round_point(flat->pathdata.Points[i].X, flat->pathdata.Points[i].Y);
        if ((type & PathPointTypePathTypeMask) == PathPointTypeStart)
            start = current = next;

        for (parts = type & PathPointTypeCloseSubpath ? 2 : 1; parts; parts--)
        {
            if (current.x != next.x || current.y != next.y)
            {
                BOOL added = kind == THIN_STROKE_HULL ? add_line_hull(stroke, current, next) :
                    add_line_pixels(stroke, current, next, kind == THIN_STROKE_DASHES, clip);

                if (!added)
                    return OutOfMemory;
            }
            current = next;
            next = start;
        }
    }
    return Ok;
}
