/*
 * PROJECT:     LiberNT GDI+
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Scaling of upright pictures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _GDIPLUS_SCALER_H
#define _GDIPLUS_SCALER_H

#define SCALE_BAND_ROWS 64
#define SCALE_BAND_PIXELS (64 * 256)
#define SCALE_MAX_SHRINK 256

enum scale_tier
{
    SCALE_TIER_INTEGER,
    SCALE_TIER_SSE2
};

struct scale_axis
{
    DOUBLE center;
    DOUBLE step;
    INT dst_count;
    INT src_size;
};

struct scale_request
{
    struct scale_axis x, y;
    InterpolationMode mode;
    BOOL flip;
};

typedef GpStatus (*scale_read)(void *context, INT x, INT y, INT width, INT rows, ARGB *pixels);
typedef GpStatus (*scale_write)(void *context, INT first_row, INT rows, const ARGB *premultiplied, INT stride);

GpStatus scale_picture(const struct scale_request *request, enum scale_tier tier,
    scale_read read, scale_write write, void *context);

#endif
