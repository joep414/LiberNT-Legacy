/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shadow of a rounded box
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

struct ShadowMask
{
    int Left, Top, Width, Height;
    std::vector<BYTE> Levels;
};

/* Widths of the three boxes that make up the Gaussian of a blur of 4 px or more */
static void
ShadowBoxes(double blur, int (&boxes)[3])
{
    int width = std::max<int>(1, (int)floor(blur / 2.0 * 3.0 * sqrt(2.0 * acos(-1.0)) / 4.0 + 0.5));

    boxes[0] = boxes[1] = width;
    boxes[2] = width + (width % 2 ? 0 : 1);
}

/* Blurs a line with the three boxes, centred; what lies outside the line is empty */
static void
BlurLine(std::vector<double> &line, std::vector<double> &work, const int (&boxes)[3])
{
    size_t length = line.size(), spread = (size_t)boxes[0] + boxes[1] + boxes[2] - 3;

    line.resize(length + spread, 0.0);
    work.resize(length + spread);
    for (int box : boxes)
    {
        double sum = 0.0;

        for (size_t i = 0; i < line.size(); i++)
        {
            sum += line[i];
            if (i >= (size_t)box)
                sum -= line[i - box];
            work[i] = sum / box;
        }
        line.swap(work);
    }
    line.erase(line.begin(), line.begin() + spread / 2);
    line.resize(length);
}

/* Edge kernel of a blur under 4 px */
static std::vector<double>
ShadowKernel(double blur)
{
    /* Edge profiles of a rounded box's shadow under 4 px of blur, measured in Chrome */
    static const double Small[4][3] = { { 0, 0, 0 }, { 25, 0, 0 }, { 67, 13, 0 }, { 90, 35, 9 } };
    std::vector<double> kernel(7, 0.0);
    int low = (int)floor(blur), high = std::min<int>(low + 1, 3);
    double part = blur - low, taps[3];

    /* FIXME: blurs between the measured whole pixels interpolate their kernels */
    for (int i = 0; i < 3; i++)
    {
        double a = (Small[low][i] - (i < 2 ? Small[low][i + 1] : 0.0)) / 255.0;
        double b = (Small[high][i] - (i < 2 ? Small[high][i + 1] : 0.0)) / 255.0;

        taps[i] = a + (b - a) * part;
    }
    kernel[3] = 1.0 - 2.0 * (taps[0] + taps[1] + taps[2]);
    for (int i = 0; i < 3; i++)
        kernel[2 - i] = kernel[4 + i] = taps[i];
    return kernel;
}

static void
BlurLine(std::vector<double> &line, std::vector<double> &work, const std::vector<double> &kernel)
{
    int length = (int)line.size(), centre = (int)kernel.size() / 2;

    work.resize(length);
    for (int x = 0; x < length; x++)
    {
        double sum = 0.0;

        for (int k = 0; k < (int)kernel.size(); k++)
        {
            int from = x + k - centre;

            if (from >= 0 && from < length)
                sum += line[from] * kernel[k];
        }
        work[x] = sum;
    }
    line.swap(work);
}

static double
BoxCoverage(double x, double y, double width, double height, double radius)
{
    double coverX = std::max<double>(0.0, std::min<double>(x + 1.0, width) - std::max<double>(x, 0.0));
    double coverY = std::max<double>(0.0, std::min<double>(y + 1.0, height) - std::max<double>(y, 0.0));
    int hits = 0;

    if (coverX <= 0.0 || coverY <= 0.0)
        return 0.0;
    if ((x + 1.0 > radius && x < width - radius) || (y + 1.0 > radius && y < height - radius))
        return coverX * coverY;
    for (int sy = 0; sy < 8; sy++)
    {
        for (int sx = 0; sx < 8; sx++)
        {
            double px = x + (sx + 0.5) / 8.0, py = y + (sy + 0.5) / 8.0;
            double cx = std::min<double>(std::max<double>(px, radius), width - radius);
            double cy = std::min<double>(std::max<double>(py, radius), height - radius);

            hits += px >= 0.0 && py >= 0.0 && px <= width && py <= height &&
                    (px - cx) * (px - cx) + (py - cy) * (py - cy) <= radius * radius;
        }
    }
    return hits / 64.0;
}

static int
ShadowReach(double blur)
{
    int boxes[3];

    if (blur < 4.0)
        return (int)ShadowKernel(blur).size() / 2 + 1;
    ShadowBoxes(blur, boxes);
    return (boxes[0] + boxes[1] + boxes[2] - 2) / 2 + 1;
}

static ShadowMask
BlurShadow(float x, float y, float boxWidth, float boxHeight, float radius, float offset, float blur)
{
    bool wide = blur >= 4.0f;
    int boxes[3] = { 1, 1, 1 };
    std::vector<double> kernel, line, work;
    ShadowMask shadow;

    if (wide)
        ShadowBoxes(blur, boxes);
    else
        kernel = ShadowKernel(blur);

    int reach = ShadowReach(blur);
    double corner = std::min<double>((double)radius, std::min<double>(boxWidth, boxHeight) / 2.0);

    shadow.Left = (int)floor(x) - reach;
    shadow.Top = (int)floor(y + offset) - reach;
    shadow.Width = (int)ceil(x + boxWidth) + reach - shadow.Left;
    shadow.Height = (int)ceil(y + boxHeight + offset) + reach - shadow.Top;
    shadow.Levels.resize((size_t)shadow.Width * shadow.Height);

    std::vector<double> mask(shadow.Levels.size());

    for (int row = 0; row < shadow.Height; row++)
    {
        line.resize(shadow.Width);
        for (int column = 0; column < shadow.Width; column++)
            line[column] = BoxCoverage(shadow.Left + column - x, shadow.Top + row - y - offset, boxWidth, boxHeight, corner);
        if (wide)
            BlurLine(line, work, boxes);
        else
            BlurLine(line, work, kernel);
        std::copy(line.begin(), line.end(), mask.begin() + (size_t)row * shadow.Width);
    }
    for (int column = 0; column < shadow.Width; column++)
    {
        line.resize(shadow.Height);
        for (int row = 0; row < shadow.Height; row++)
            line[row] = mask[(size_t)row * shadow.Width + column];
        if (wide)
            BlurLine(line, work, boxes);
        else
            BlurLine(line, work, kernel);
        for (int row = 0; row < shadow.Height; row++)
            shadow.Levels[(size_t)row * shadow.Width + column] =
                (BYTE)lround(std::min<double>(1.0, std::max<double>(0.0, line[row])) * 255.0);
    }
    return shadow;
}

struct ShadowShape
{
    float X, Y, Width, Height, Radius, Offset, Blur;

    bool operator==(const ShadowShape &other) const
    {
        return X == other.X && Y == other.Y && Width == other.Width && Height == other.Height &&
               Radius == other.Radius && Offset == other.Offset && Blur == other.Blur;
    }
};

/* Not thread safe: only the window's thread paints */
static const ShadowMask &
CachedShadow(const ShadowShape &shape)
{
    static std::vector<std::pair<ShadowShape, ShadowMask>> cache;

    for (const auto &entry : cache)
    {
        if (entry.first == shape)
            return entry.second;
    }
    if (cache.size() >= 16)
        cache.clear();
    cache.push_back(std::make_pair(shape, BlurShadow(shape.X, shape.Y, shape.Width, shape.Height, shape.Radius,
                                                     shape.Offset, shape.Blur)));
    return cache.back().second;
}

/* The middle of a large box is flat, so only a box reduced to its edges is blurred and the middle is repeated */
static ShadowMask
MakeShadow(float x, float y, float boxWidth, float boxHeight, float radius, float offset, float blur)
{
    float left = floorf(x), top = floorf(y);
    float limit = 2.0f * (ceilf(std::min<float>(radius, std::min<float>(boxWidth, boxHeight) / 2.0f)) +
                          2.0f * ShadowReach(blur)) + 2.0f;
    int cutX = (int)std::max<float>(0.0f, floorf(boxWidth - limit));
    int cutY = (int)std::max<float>(0.0f, floorf(boxHeight - limit));
    const ShadowMask &edge = CachedShadow({ x - left, y - top, boxWidth - cutX, boxHeight - cutY, radius, offset, blur });
    int middleX = edge.Width / 2, middleY = edge.Height / 2;
    ShadowMask shadow;

    shadow.Left = edge.Left + (int)left;
    shadow.Top = edge.Top + (int)top;
    shadow.Width = edge.Width + cutX;
    shadow.Height = edge.Height + cutY;
    shadow.Levels.reserve((size_t)shadow.Width * shadow.Height);
    for (int row = 0; row < shadow.Height; row++)
    {
        int from = row < middleY ? row : std::max<int>(middleY, row - cutY);
        auto line = edge.Levels.begin() + (size_t)from * edge.Width;

        shadow.Levels.insert(shadow.Levels.end(), line, line + middleX);
        shadow.Levels.insert(shadow.Levels.end(), (size_t)cutX, line[middleX]);
        shadow.Levels.insert(shadow.Levels.end(), line + middleX, line + edge.Width);
    }
    return shadow;
}
