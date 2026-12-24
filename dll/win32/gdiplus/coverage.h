/*
 * PROJECT:     LiberNT GDI+
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Curve subdivision and scanline coverage of paths
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define COVERAGE_SCALE_X 8
#define COVERAGE_SCALE_Y 4
#define COVERAGE_FULL (COVERAGE_SCALE_X * COVERAGE_SCALE_Y)
#define COVERAGE_MAX_COORD ((1 << 22) + (1 << 16))

struct coverage_span
{
    INT x;
    INT width;
    UINT coverage;
};

struct coverage_raster;

struct curve_axis
{
    LONGLONG position;
    LONGLONG step;
    LONGLONG next_bend;
    LONGLONG bend;
};

struct curve_stepper
{
    struct curve_axis x;
    struct curve_axis y;
    LONGLONG tolerance;
    INT bits;
    UINT steps;
};

/* Points are in units of 1 / CURVE_POINT_SCALE. */
#define CURVE_POINT_SCALE 16

POINT curve_round_point(REAL x, REAL y);

void curve_start(struct curve_stepper *curve, POINT p0, POINT p1, POINT p2, POINT p3);

BOOL curve_next(struct curve_stepper *curve, POINT *point);

GpStatus coverage_create(const GpPointF *points, const BYTE *types, INT count, GpFillMode fill,
    BOOL antialias, INT width, INT height, struct coverage_raster **raster);

INT coverage_next_rows(struct coverage_raster *raster, const struct coverage_span **spans, INT *count);

void coverage_destroy(struct coverage_raster *raster);

enum thin_stroke
{
    THIN_STROKE_HULL,
    THIN_STROKE_PIXELS,
    THIN_STROKE_DASHES,
};

GpStatus stroke_thin_lines(const GpPath *flat, enum thin_stroke kind, const RECT *clip, GpPath *stroke);
