/*
 * PROJECT:     LiberNT GDI+
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Curve subdivision and scanline coverage of paths
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "objbase.h"
#include "gdiplus.h"
#include "coverage.h"

#define FIXED_ONE CURVE_POINT_SCALE
#define CURVE_BITS 13
#define CURVE_TOLERANCE 24
#define LARGE_CURVE_EXTENT 16384
#define LARGE_CURVE_BITS 24
#define LARGE_CURVE_TOLERANCE 64

struct coverage_edge
{
    INT top;
    INT bottom;
    INT x;
    INT step;
    INT remainder;
    INT remainder_step;
    INT divisor;
    INT direction;
};

struct coverage_raster
{
    INT width;
    INT height;
    INT scale_x;
    INT scale_y;
    INT weight;
    INT row;
    GpFillMode fill;
    struct coverage_edge *edges;
    INT edge_count;
    INT edge_capacity;
    INT next_edge;
    struct coverage_edge **active;
    INT active_count;
    INT *delta;
    INT touched_first;
    INT touched_last;
    struct coverage_span *spans;
};

static LONGLONG floor_divide(LONGLONG numerator, LONGLONG divisor)
{
    LONGLONG quotient = numerator / divisor;

    assert(divisor > 0);
    return quotient - (quotient * divisor > numerator);
}

static INT first_sample(INT coordinate)
{
    return (INT)floor_divide((LONGLONG)coordinate + FIXED_ONE - 1, FIXED_ONE);
}

static BOOL add_edge(struct coverage_raster *raster, POINT from, POINT to)
{
    struct coverage_edge *edge;
    LONGLONG numerator, quotient, dx, dy;
    INT direction = 1, top, bottom;

    if (from.y > to.y)
    {
        POINT swap = from;

        from = to;
        to = swap;
        direction = -1;
    }
    from.x *= raster->scale_x;
    from.y *= raster->scale_y;
    to.x *= raster->scale_x;
    to.y *= raster->scale_y;
    top = max(first_sample(from.y), 0);
    bottom = min(first_sample(to.y), raster->height * raster->scale_y);
    if (top >= bottom)
        return TRUE;

    if (raster->edge_count == raster->edge_capacity)
    {
        INT capacity = raster->edge_capacity ? raster->edge_capacity * 2 : 32;

        if (capacity > INT_MAX / 2 / (INT)sizeof(*edge))
            return FALSE;
        edge = realloc(raster->edges, capacity * sizeof(*edge));
        if (!edge)
            return FALSE;
        raster->edges = edge;
        raster->edge_capacity = capacity;
    }

    edge = &raster->edges[raster->edge_count++];
    dx = (LONGLONG)to.x - from.x;
    dy = (LONGLONG)to.y - from.y;
    assert(dy > 0);
    edge->top = top;
    edge->bottom = bottom;
    edge->direction = direction;
    edge->divisor = (INT)dy;

    /* x is the first sample at or right of the edge. The remainder is kept in units of FIXED_ONE. */
    numerator = from.x * dy + ((LONGLONG)top * FIXED_ONE - from.y) * dx + dy * FIXED_ONE - 1;
    quotient = floor_divide(numerator, dy * FIXED_ONE);
    edge->x = (INT)quotient;
    edge->remainder = (INT)((numerator - quotient * dy * FIXED_ONE) / FIXED_ONE);

    edge->step = (INT)floor_divide(dx, dy);
    edge->remainder_step = (INT)(dx - edge->step * dy);

    assert(edge->remainder >= 0 && edge->remainder < edge->divisor);
    assert(edge->remainder_step >= 0 && edge->remainder_step < edge->divisor);
    return TRUE;
}

static INT vertex_coordinate(double value)
{
    double rounded = floor(value * 256 + 0.5);

    if (!(rounded >= INT_MIN && rounded <= INT_MAX))
        rounded = INT_MIN;
    return (INT)ceil(rounded / (256 / FIXED_ONE));
}

POINT curve_round_point(REAL x, REAL y)
{
    POINT result;

    result.x = vertex_coordinate(x);
    result.y = vertex_coordinate(y);
    return result;
}

static void start_axis(struct curve_axis *axis, INT p0, INT p1, INT p2, INT p3, INT bits)
{
    axis->position = (LONGLONG)p0 * (1 << bits);
    axis->step = ((LONGLONG)p3 - p0) * (1 << bits);
    axis->next_bend = 6 * ((LONGLONG)p1 - 2 * (LONGLONG)p2 + p3) * (1 << bits);
    axis->bend = 6 * ((LONGLONG)p0 - 2 * (LONGLONG)p1 + p2) * (1 << bits);
}

static void halve_curve_step(struct curve_axis *axis)
{
    axis->next_bend = (axis->next_bend + axis->bend) >> 3;
    axis->step = (axis->step - axis->next_bend) >> 1;
    axis->bend >>= 2;
}

static void double_curve_step(struct curve_axis *axis)
{
    axis->step = 2 * axis->step + axis->next_bend;
    axis->bend *= 4;
    axis->next_bend = 8 * axis->next_bend - axis->bend;
}

static void advance_curve(struct curve_axis *axis)
{
    LONGLONG bend = axis->next_bend;

    axis->position += axis->step;
    axis->step += bend;
    axis->next_bend = 2 * bend - axis->bend;
    axis->bend = bend;
}

static BOOL bend_within(const struct curve_stepper *curve)
{
    LONGLONG limit = curve->tolerance;

    return curve->x.bend <= limit && curve->x.bend >= -limit &&
           curve->x.next_bend <= limit && curve->x.next_bend >= -limit &&
           curve->y.bend <= limit && curve->y.bend >= -limit &&
           curve->y.next_bend <= limit && curve->y.next_bend >= -limit;
}

static void halve_steps(struct curve_stepper *curve)
{
    halve_curve_step(&curve->x);
    halve_curve_step(&curve->y);
    curve->steps *= 2;
    assert(curve->steps && curve->steps <= 1u << 20);
}

static void double_steps(struct curve_stepper *curve)
{
    assert(!(curve->steps & 1));
    double_curve_step(&curve->x);
    double_curve_step(&curve->y);
    curve->steps /= 2;
}

void curve_start(struct curve_stepper *curve, POINT p0, POINT p1, POINT p2, POINT p3)
{
    LONGLONG width = (LONGLONG)max(max(p0.x, p1.x), max(p2.x, p3.x)) - min(min(p0.x, p1.x), min(p2.x, p3.x));
    LONGLONG height = (LONGLONG)max(max(p0.y, p1.y), max(p2.y, p3.y)) - min(min(p0.y, p1.y), min(p2.y, p3.y));
    BOOL large = width >= LARGE_CURVE_EXTENT || height >= LARGE_CURVE_EXTENT;

    curve->bits = large ? LARGE_CURVE_BITS : CURVE_BITS;
    curve->tolerance = (LONGLONG)(large ? LARGE_CURVE_TOLERANCE : CURVE_TOLERANCE) << curve->bits;
    curve->steps = 1;
    start_axis(&curve->x, p0.x, p1.x, p2.x, p3.x, curve->bits);
    start_axis(&curve->y, p0.y, p1.y, p2.y, p3.y, curve->bits);
    while (!bend_within(curve))
        halve_steps(curve);
}

/* Adaptive forward differencing: the step halves or doubles to keep the second difference within the tolerance. */
BOOL curve_next(struct curve_stepper *curve, POINT *point)
{
    LONGLONG half = (LONGLONG)1 << (curve->bits - 1);

    if (!curve->steps)
        return FALSE;

    advance_curve(&curve->x);
    advance_curve(&curve->y);
    curve->steps--;
    point->x = (INT)((curve->x.position + half) >> curve->bits);
    point->y = (INT)((curve->y.position + half) >> curve->bits);
    if (!curve->steps)
        return TRUE;

    if (!bend_within(curve))
        halve_steps(curve);
    while (!(curve->steps & 1))
    {
        struct curve_stepper doubled = *curve;

        double_steps(&doubled);
        if (!bend_within(&doubled))
            break;
        *curve = doubled;
    }
    return TRUE;
}

static BOOL add_bezier(struct coverage_raster *raster, const GpPointF *points, POINT *current)
{
    POINT end = curve_round_point(points[3].X, points[3].Y), next;
    struct curve_stepper curve;

    curve_start(&curve, *current, curve_round_point(points[1].X, points[1].Y),
                curve_round_point(points[2].X, points[2].Y), end);
    while (curve_next(&curve, &next))
    {
        if (!curve.steps)
            next = end;
        if (!add_edge(raster, *current, next))
            return FALSE;
        *current = next;
    }
    return TRUE;
}

static BOOL is_rectangle(const GpPointF *points, const BYTE *types, INT count)
{
    INT i;

    if (count != 4 && !(count == 5 && points[4].X == points[0].X && points[4].Y == points[0].Y))
        return FALSE;
    for (i = 1; i < count; i++)
    {
        if ((types[i] & PathPointTypePathTypeMask) != PathPointTypeLine)
            return FALSE;
    }
    if (points[0].Y == points[1].Y)
        return points[1].X == points[2].X && points[2].Y == points[3].Y && points[3].X == points[0].X;
    return points[0].X == points[1].X && points[1].Y == points[2].Y &&
           points[2].X == points[3].X && points[3].Y == points[0].Y;
}

static GpStatus add_rectangle(struct coverage_raster *raster, const GpPointF *points)
{
    POINT corners[4];
    INT i;

    for (i = 0; i < 4; i++)
    {
        corners[i].x = (INT)floor(points[i].X * (double)FIXED_ONE + 0.5);
        corners[i].y = (INT)floor(points[i].Y * (double)FIXED_ONE + 0.5);
    }
    for (i = 0; i < 4; i++)
    {
        if (!add_edge(raster, corners[i], corners[(i + 1) % 4]))
            return OutOfMemory;
    }
    return Ok;
}

static GpStatus add_path(struct coverage_raster *raster, const GpPointF *points, const BYTE *types, INT count)
{
    POINT start = {0, 0}, current = {0, 0};
    INT i;

    for (i = 0; i < count; i++)
    {
        if (!(points[i].X > -COVERAGE_MAX_COORD && points[i].X < COVERAGE_MAX_COORD &&
              points[i].Y > -COVERAGE_MAX_COORD && points[i].Y < COVERAGE_MAX_COORD))
            return NotImplemented;
    }
    /* Without antialiasing Windows 11 rounds the corners of a lone rectangle to the nearest 1/16 pixel, not up. */
    if (raster->scale_x == 1 && is_rectangle(points, types, count))
        return add_rectangle(raster, points);

    for (i = 0; i < count; i++)
    {
        POINT next;

        switch (types[i] & PathPointTypePathTypeMask)
        {
        case PathPointTypeStart:
            if (!add_edge(raster, current, start))
                return OutOfMemory;
            start = curve_round_point(points[i].X, points[i].Y);
            current = start;
            break;
        case PathPointTypeLine:
            if (i == 0)
                return GenericError;
            next = curve_round_point(points[i].X, points[i].Y);
            if (!add_edge(raster, current, next))
                return OutOfMemory;
            current = next;
            break;
        case PathPointTypeBezier:
            if (i == 0 || count - i < 3 ||
                (types[i + 1] & PathPointTypePathTypeMask) != PathPointTypeBezier ||
                (types[i + 2] & PathPointTypePathTypeMask) != PathPointTypeBezier)
                return GenericError;
            if (!add_bezier(raster, &points[i - 1], &current))
                return OutOfMemory;
            i += 2;
            break;
        default:
            return GenericError;
        }

        if (types[i] & PathPointTypeCloseSubpath)
        {
            if (!add_edge(raster, current, start))
                return OutOfMemory;
            current = start;
        }
    }
    return add_edge(raster, current, start) ? Ok : OutOfMemory;
}

static int __cdecl compare_edges(const void *left, const void *right)
{
    const struct coverage_edge *a = left, *b = right;

    return (a->top > b->top) - (a->top < b->top);
}

GpStatus coverage_create(const GpPointF *points, const BYTE *types, INT count, GpFillMode fill,
    BOOL antialias, INT width, INT height, struct coverage_raster **result)
{
    struct coverage_raster *raster;
    GpStatus status;

    assert(points && types && result);
    assert(width > 0 && height > 0);

    *result = NULL;
    if (width >= COVERAGE_MAX_COORD || height >= COVERAGE_MAX_COORD)
        return OutOfMemory;

    raster = calloc(1, sizeof(*raster));
    if (!raster)
        return OutOfMemory;
    raster->width = width;
    raster->height = height;
    raster->scale_x = antialias ? COVERAGE_SCALE_X : 1;
    raster->scale_y = antialias ? COVERAGE_SCALE_Y : 1;
    raster->weight = COVERAGE_FULL / (raster->scale_x * raster->scale_y);
    raster->fill = fill;
    raster->touched_first = width;
    raster->touched_last = -1;

    status = add_path(raster, points, types, count);
    if (status == Ok)
    {
        raster->active = malloc(max(raster->edge_count, 1) * sizeof(*raster->active));
        raster->delta = calloc(width + 2, sizeof(*raster->delta));
        raster->spans = malloc(width * sizeof(*raster->spans));
        if (!raster->active || !raster->delta || !raster->spans)
            status = OutOfMemory;
    }
    if (status != Ok)
    {
        coverage_destroy(raster);
        return status;
    }

    if (raster->edge_count > 1)
        qsort(raster->edges, raster->edge_count, sizeof(*raster->edges), compare_edges);
    *result = raster;
    return Ok;
}

void coverage_destroy(struct coverage_raster *raster)
{
    if (!raster)
        return;
    free(raster->spans);
    free(raster->delta);
    free(raster->active);
    free(raster->edges);
    free(raster);
}

static void sort_active_edges(struct coverage_raster *raster)
{
    INT i, j;

    for (i = 1; i < raster->active_count; i++)
    {
        struct coverage_edge *edge = raster->active[i];

        for (j = i; j > 0 && raster->active[j - 1]->x > edge->x; j--)
            raster->active[j] = raster->active[j - 1];
        raster->active[j] = edge;
    }
}

static void add_samples(struct coverage_raster *raster, INT left, INT right, INT weight)
{
    INT first, last, before, after;

    left = max(left, 0);
    right = min(right, raster->width * raster->scale_x);
    if (left >= right)
        return;

    first = left / raster->scale_x;
    last = right / raster->scale_x;
    before = left % raster->scale_x * weight;
    after = right % raster->scale_x * weight;
    raster->delta[first] += raster->scale_x * weight - before;
    raster->delta[first + 1] += before;
    raster->delta[last] += after - raster->scale_x * weight;
    raster->delta[last + 1] -= after;
    raster->touched_first = min(raster->touched_first, first);
    raster->touched_last = max(raster->touched_last, last + 1);
}

static void add_scanline(struct coverage_raster *raster, INT weight)
{
    INT i, left = 0, winding = 0;

    sort_active_edges(raster);
    for (i = 0; i < raster->active_count; i++)
    {
        const struct coverage_edge *edge = raster->active[i];

        if (!winding)
            left = edge->x;
        if (raster->fill == FillModeAlternate)
            winding ^= 1;
        else
            winding += edge->direction;
        if (!winding)
            add_samples(raster, left, edge->x, weight);
    }
    assert(!winding);
}

static void start_edges(struct coverage_raster *raster, INT scanline)
{
    while (raster->next_edge < raster->edge_count && raster->edges[raster->next_edge].top <= scanline)
    {
        assert(raster->edges[raster->next_edge].top == scanline);
        raster->active[raster->active_count++] = &raster->edges[raster->next_edge++];
    }
}

static void step_edges(struct coverage_raster *raster, INT scanline)
{
    INT i, kept = 0;

    for (i = 0; i < raster->active_count; i++)
    {
        struct coverage_edge *edge = raster->active[i];

        assert(edge->bottom >= scanline);
        if (edge->bottom == scanline)
            continue;
        edge->x += edge->step;
        edge->remainder += edge->remainder_step;
        if (edge->remainder >= edge->divisor)
        {
            edge->remainder -= edge->divisor;
            edge->x++;
        }
        raster->active[kept++] = edge;
    }
    raster->active_count = kept;
}

static INT count_equal_rows(const struct coverage_raster *raster)
{
    INT i, last = raster->height * raster->scale_y;

    if (raster->next_edge < raster->edge_count)
        last = min(last, raster->edges[raster->next_edge].top);
    for (i = 0; i < raster->active_count; i++)
    {
        const struct coverage_edge *edge = raster->active[i];

        if (edge->step || edge->remainder_step)
            return 0;
        last = min(last, edge->bottom);
    }
    return last / raster->scale_y - raster->row;
}

static INT collect_spans(struct coverage_raster *raster)
{
    INT x, start = 0, count = 0, coverage = 0;

    for (x = raster->touched_first; x <= raster->touched_last; x++)
    {
        INT change = raster->delta[x];

        if (!change)
            continue;
        raster->delta[x] = 0;
        if (coverage)
        {
            assert(count < raster->width);
            raster->spans[count].x = start;
            raster->spans[count].width = x - start;
            raster->spans[count].coverage = coverage;
            count++;
        }
        coverage += change;
        assert(coverage >= 0 && coverage <= COVERAGE_FULL);
        start = x;
    }
    assert(!coverage);
    raster->touched_first = raster->width;
    raster->touched_last = -1;
    return count;
}

/* Returns how many rows, from the one after the last call, have the given spans; 0 at the end. */
INT coverage_next_rows(struct coverage_raster *raster, const struct coverage_span **spans, INT *count)
{
    INT i, rows, scanline = raster->row * raster->scale_y;

    if (raster->row >= raster->height)
        return 0;

    start_edges(raster, scanline);
    rows = count_equal_rows(raster);
    if (rows > 0)
    {
        add_scanline(raster, raster->weight * raster->scale_y);
        step_edges(raster, scanline + rows * raster->scale_y);
    }
    else
    {
        rows = 1;
        for (i = 0; i < raster->scale_y; i++, scanline++)
        {
            if (i)
                start_edges(raster, scanline);
            add_scanline(raster, raster->weight);
            step_edges(raster, scanline + 1);
        }
    }

    *count = collect_spans(raster);
    *spans = raster->spans;
    raster->row += rows;
    assert(raster->row <= raster->height);
    return rows;
}
