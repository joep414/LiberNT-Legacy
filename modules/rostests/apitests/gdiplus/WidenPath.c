/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the outlines GdipWidenPath makes for caps, dashes and scaled pens
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <math.h>
#include <wingdi.h>
#include <objidl.h>
#include <gdiplus.h>

enum
{
    FILLED_CAP = 0x100, OPEN_CAP, CLOSED_CAP, NOTCHED_CAP, BLOCKY_CAP, ARROW_CAP, OPEN_ARROW_CAP, JOINED_CAP
};

static const struct
{
    BOOL Fill;
    BOOL Close;
    REAL Inset;
    REAL Scale;
    INT Count;
    GpPointF Points[4];
} Caps[] =
{
    { TRUE, TRUE, 2.0f, 1.0f, 3, { { -1.0f, -1.0f }, { 1.0f, -1.0f }, { 0.0f, 1.0f } } },
    { FALSE, FALSE, 0.0f, 1.0f, 3, { { -4.0f, -5.0f }, { 0.0f, 0.0f }, { 4.0f, -5.0f } } },
    { FALSE, TRUE, 1.0f, 2.0f, 3, { { -2.0f, -2.0f }, { 2.0f, -2.0f }, { 0.0f, 1.0f } } },
    { TRUE, TRUE, 0.0f, 1.0f, 4, { { -4.0f, -6.0f }, { 0.0f, -2.0f }, { 4.0f, -6.0f }, { 0.0f, 3.0f } } },
    { TRUE, TRUE, 0.0f, 1.0f, 4, { { -2.0f, -3.0f }, { 2.0f, -3.0f }, { 2.0f, 1.0f }, { -2.0f, 1.0f } } },
};

static const struct
{
    INT Count;
    BOOL Bezier;
    BOOL Close;
    GpPointF Points[4];
} Lines[] =
{
    { 2, FALSE, FALSE, { { 0.0f, 30.0f }, { 60.0f, 30.0f } } },
    { 2, FALSE, FALSE, { { 0.0f, 4.0f }, { 8.0f, 4.0f } } },
    { 3, FALSE, FALSE, { { 0.0f, 30.0f }, { 50.0f, 30.0f }, { 50.0f, 31.0f } } },
    { 2, FALSE, FALSE, { { 0.0f, 30.0f }, { 2.0f, 30.0f } } },
    { 4, TRUE, FALSE, { { 0.0f, 0.0f }, { 0.0f, 20.0f }, { 20.0f, 20.0f }, { 20.0f, 0.0f } } },
    { 3, FALSE, TRUE, { { 0.0f, 0.0f }, { 20.0f, 0.0f }, { 20.0f, 20.0f } } },
};

static const REAL Scales[][2] = { { 1.0f, 1.0f }, { 3.0f, 3.0f }, { 4.0f, 0.5f }, { 0.5f, 4.0f } };

static const struct
{
    const char *Name;
    INT Line;
    REAL Width;
    GpUnit Unit;
    INT StartCap;
    INT EndCap;
    BOOL Dash;
    INT Scale;
    INT First;
    INT Count;
} Cases[] =
{
    { "arrow", 0, 0.5f, UnitWorld, LineCapFlat, LineCapArrowAnchor, FALSE, 0, 0, 7 },
    { "arrow", 0, 0.5f, UnitWorld, LineCapFlat, LineCapArrowAnchor, FALSE, 1, 7, 7 },
    { "scaled filled cap", 0, 0.5f, UnitWorld, LineCapFlat, FILLED_CAP, FALSE, 1, 14, 7 },
    { "scaled open cap", 0, 0.5f, UnitWorld, LineCapFlat, OPEN_CAP, FALSE, 1, 21, 11 },
    { "arrow", 0, 1.0f, UnitWorld, LineCapFlat, LineCapArrowAnchor, FALSE, 0, 32, 7 },
    { "arrow", 0, 1.0f, UnitWorld, LineCapFlat, LineCapArrowAnchor, FALSE, 1, 39, 7 },
    { "scaled filled cap", 0, 1.0f, UnitWorld, LineCapFlat, FILLED_CAP, FALSE, 1, 46, 7 },
    { "scaled open cap", 0, 1.0f, UnitWorld, LineCapFlat, OPEN_CAP, FALSE, 1, 53, 11 },
    { "arrow", 0, 3.0f, UnitWorld, LineCapFlat, LineCapArrowAnchor, FALSE, 0, 64, 7 },
    { "arrow", 0, 3.0f, UnitWorld, LineCapFlat, LineCapArrowAnchor, FALSE, 1, 71, 7 },
    { "scaled filled cap", 0, 3.0f, UnitWorld, LineCapFlat, FILLED_CAP, FALSE, 1, 78, 7 },
    { "scaled open cap", 0, 3.0f, UnitWorld, LineCapFlat, OPEN_CAP, FALSE, 1, 85, 11 },
    { "filled cap", 0, 0.5f, UnitWorld, LineCapFlat, FILLED_CAP, FALSE, 0, 96, 7 },
    { "open cap", 0, 0.5f, UnitWorld, LineCapFlat, OPEN_CAP, FALSE, 0, 103, 11 },
    { "closed cap", 0, 1.0f, UnitWorld, LineCapFlat, CLOSED_CAP, FALSE, 0, 114, 13 },
    { "stretched arrow", 0, 1.0f, UnitWorld, LineCapFlat, LineCapArrowAnchor, FALSE, 2, 127, 7 },
    { "stretched dashes", 0, 1.0f, UnitWorld, LineCapFlat, LineCapFlat, TRUE, 2, 134, 60 },
    { "short stretched dashes", 1, 0.3f, UnitWorld, LineCapFlat, LineCapFlat, TRUE, 3, 194, 28 },
    { "thin dashes", 1, 0.3f, UnitWorld, LineCapFlat, LineCapFlat, TRUE, 1, 222, 24 },
    { "stretched filled cap", 0, 3.0f, UnitWorld, LineCapFlat, FILLED_CAP, FALSE, 2, 246, 7 },
    { "arrow", 0, 0.5f, UnitPixel, LineCapFlat, LineCapArrowAnchor, FALSE, 0, 253, 7 },
    { "arrow", 0, 0.5f, UnitPixel, LineCapFlat, LineCapArrowAnchor, FALSE, 1, 260, 7 },
    { "scaled filled cap", 0, 0.5f, UnitPixel, LineCapFlat, FILLED_CAP, FALSE, 1, 267, 7 },
    { "scaled open cap", 0, 0.5f, UnitPixel, LineCapFlat, OPEN_CAP, FALSE, 1, 274, 11 },
    { "arrow", 0, 1.0f, UnitPixel, LineCapFlat, LineCapArrowAnchor, FALSE, 0, 285, 7 },
    { "arrow", 0, 1.0f, UnitPixel, LineCapFlat, LineCapArrowAnchor, FALSE, 1, 292, 7 },
    { "scaled filled cap", 0, 1.0f, UnitPixel, LineCapFlat, FILLED_CAP, FALSE, 1, 299, 7 },
    { "scaled open cap", 0, 1.0f, UnitPixel, LineCapFlat, OPEN_CAP, FALSE, 1, 306, 11 },
    { "arrow", 0, 3.0f, UnitPixel, LineCapFlat, LineCapArrowAnchor, FALSE, 0, 317, 7 },
    { "arrow", 0, 3.0f, UnitPixel, LineCapFlat, LineCapArrowAnchor, FALSE, 1, 324, 7 },
    { "scaled filled cap", 0, 3.0f, UnitPixel, LineCapFlat, FILLED_CAP, FALSE, 1, 331, 7 },
    { "scaled open cap", 0, 3.0f, UnitPixel, LineCapFlat, OPEN_CAP, FALSE, 1, 338, 11 },
    { "filled cap", 0, 0.5f, UnitPixel, LineCapFlat, FILLED_CAP, FALSE, 0, 349, 7 },
    { "open cap", 0, 0.5f, UnitPixel, LineCapFlat, OPEN_CAP, FALSE, 0, 356, 11 },
    { "closed cap", 0, 1.0f, UnitPixel, LineCapFlat, CLOSED_CAP, FALSE, 0, 367, 13 },
    { "stretched arrow", 0, 1.0f, UnitPixel, LineCapFlat, LineCapArrowAnchor, FALSE, 2, 380, 7 },
    { "stretched dashes", 0, 1.0f, UnitPixel, LineCapFlat, LineCapFlat, TRUE, 2, 387, 240 },
    { "short stretched dashes", 1, 0.3f, UnitPixel, LineCapFlat, LineCapFlat, TRUE, 3, 627, 4 },
    { "thin dashes", 1, 0.3f, UnitPixel, LineCapFlat, LineCapFlat, TRUE, 1, 631, 24 },
    { "stretched filled cap", 0, 3.0f, UnitPixel, LineCapFlat, FILLED_CAP, FALSE, 2, 655, 7 },
    { "corner near the tip", 2, 3.0f, UnitPixel, LineCapFlat, LineCapSquareAnchor, FALSE, 0, 662, 8 },
    { "line shorter than the cap", 3, 3.0f, UnitPixel, LineCapFlat, LineCapSquareAnchor, FALSE, 0, 670, 4 },
    { "corner near the tip", 2, 3.0f, UnitPixel, LineCapFlat, LineCapRoundAnchor, FALSE, 0, 674, 17 },
    { "line shorter than the cap", 3, 3.0f, UnitPixel, LineCapFlat, LineCapRoundAnchor, FALSE, 0, 691, 13 },
    { "corner near the tip", 2, 3.0f, UnitPixel, LineCapFlat, LineCapDiamondAnchor, FALSE, 0, 704, 8 },
    { "line shorter than the cap", 3, 3.0f, UnitPixel, LineCapFlat, LineCapDiamondAnchor, FALSE, 0, 712, 4 },
    { "corner near the tip", 2, 3.0f, UnitPixel, LineCapFlat, LineCapArrowAnchor, FALSE, 0, 716, 7 },
    { "line shorter than the cap", 3, 3.0f, UnitPixel, LineCapFlat, LineCapArrowAnchor, FALSE, 0, 723, 3 },
    { "corner near the tip", 2, 3.0f, UnitPixel, LineCapFlat, FILLED_CAP, FALSE, 0, 726, 7 },
    { "line shorter than the cap", 3, 3.0f, UnitPixel, LineCapFlat, FILLED_CAP, FALSE, 0, 733, 3 },
    { "corner near the tip", 2, 3.0f, UnitPixel, LineCapFlat, OPEN_CAP, FALSE, 0, 736, 11 },
    { "line shorter than the cap", 3, 3.0f, UnitPixel, LineCapFlat, OPEN_CAP, FALSE, 0, 747, 7 },
    { "corner near the tip", 2, 3.0f, UnitPixel, LineCapFlat, NOTCHED_CAP, FALSE, 0, 754, 8 },
    { "line shorter than the cap", 3, 3.0f, UnitPixel, LineCapFlat, NOTCHED_CAP, FALSE, 0, 762, 4 },
    { "corner near the tip", 2, 3.0f, UnitPixel, LineCapFlat, BLOCKY_CAP, FALSE, 0, 766, 8 },
    { "line shorter than the cap", 3, 3.0f, UnitPixel, LineCapFlat, BLOCKY_CAP, FALSE, 0, 774, 4 },
    { "curve", 4, 3.0f, UnitPixel, LineCapFlat, LineCapArrowAnchor, FALSE, 0, 778, 49 },
    { "start cap", 0, 3.0f, UnitPixel, LineCapArrowAnchor, LineCapFlat, FALSE, 0, 827, 7 },
    { "curve", 4, 3.0f, UnitPixel, LineCapFlat, FILLED_CAP, FALSE, 0, 834, 53 },
    { "start cap", 0, 3.0f, UnitPixel, FILLED_CAP, LineCapFlat, FALSE, 0, 887, 7 },
    { "curve", 4, 3.0f, UnitPixel, LineCapFlat, ARROW_CAP, FALSE, 0, 894, 49 },
    { "start cap", 0, 3.0f, UnitPixel, ARROW_CAP, LineCapFlat, FALSE, 0, 943, 7 },
    { "curve", 4, 3.0f, UnitPixel, LineCapFlat, OPEN_ARROW_CAP, FALSE, 0, 950, 56 },
    { "start cap", 0, 3.0f, UnitPixel, OPEN_ARROW_CAP, LineCapFlat, FALSE, 0, 1006, 11 },
    { "both caps", 0, 3.0f, UnitPixel, LineCapArrowAnchor, LineCapArrowAnchor, FALSE, 0, 1017, 10 },
    { "dashed line with a cap", 0, 3.0f, UnitPixel, LineCapFlat, LineCapArrowAnchor, TRUE, 0, 1027, 23 },
    { "dash ends at the line end", 1, 1.0f, UnitPixel, LineCapFlat, LineCapFlat, TRUE, 0, 1050, 8 },
    { "cap joins and caps", 0, 3.0f, UnitPixel, LineCapFlat, JOINED_CAP, FALSE, 0, 1058, 12 },
    { "closed path", 5, 3.0f, UnitPixel, LineCapFlat, LineCapArrowAnchor, FALSE, 0, 1070, 9 },
    { "UnitPoint", 0, 3.0f, UnitPoint, LineCapFlat, LineCapFlat, FALSE, 0, 1079, 0 },
    { "UnitInch", 0, 3.0f, UnitInch, LineCapFlat, LineCapFlat, FALSE, 0, 1079, 0 },
    { "UnitDocument", 0, 3.0f, UnitDocument, LineCapFlat, LineCapFlat, FALSE, 0, 1079, 0 },
    { "UnitMillimeter", 0, 3.0f, UnitMillimeter, LineCapFlat, LineCapFlat, FALSE, 0, 1079, 0 },
};

static const GpPointF Outlines[] =
{
    { 0.0f, 29.5f }, { 59.0f, 29.5f }, { 59.0f, 30.5f }, { 0.0f, 30.5f },
    { 60.0f, 30.0f }, { 56.536f, 32.0f }, { 56.536f, 28.0f }, { 0.0f, 89.25f },
    { 178.5f, 89.25f }, { 178.5f, 90.75f }, { 0.0f, 90.75f }, { 180.0f, 90.0f },
    { 176.536f, 92.0f }, { 176.536f, 88.0f }, { 0.0f, 89.25f }, { 177.0f, 89.25f },
    { 177.0f, 90.75f }, { 0.0f, 90.75f }, { 178.0f, 92.0f }, { 178.0f, 88.0f },
    { 182.0f, 90.0f }, { 0.0f, 89.25f }, { 180.0f, 89.25f }, { 180.0f, 90.75f },
    { 0.0f, 90.75f }, { 172.031f, 95.414f }, { 179.531f, 89.414f }, { 179.531f, 90.586f },
    { 172.031f, 84.586f }, { 172.969f, 83.414f }, { 181.201f, 90.0f }, { 172.969f, 96.586f },
    { 0.0f, 29.5f }, { 59.0f, 29.5f }, { 59.0f, 30.5f }, { 0.0f, 30.5f },
    { 60.0f, 30.0f }, { 56.536f, 32.0f }, { 56.536f, 28.0f }, { 0.0f, 88.5f },
    { 177.0f, 88.5f }, { 177.0f, 91.5f }, { 0.0f, 91.5f }, { 180.0f, 90.0f },
    { 174.804f, 93.0f }, { 174.804f, 87.0f }, { 0.0f, 88.5f }, { 174.0f, 88.5f },
    { 174.0f, 91.5f }, { 0.0f, 91.5f }, { 177.0f, 93.0f }, { 177.0f, 87.0f },
    { 183.0f, 90.0f }, { 0.0f, 88.5f }, { 180.0f, 88.5f }, { 180.0f, 91.5f },
    { 0.0f, 91.5f }, { 164.063f, 100.829f }, { 179.063f, 88.829f }, { 179.063f, 91.171f },
    { 164.063f, 79.171f }, { 165.937f, 76.829f }, { 182.401f, 90.0f }, { 165.937f, 103.171f },
    { 0.0f, 28.5f }, { 57.0f, 28.5f }, { 57.0f, 31.5f }, { 0.0f, 31.5f },
    { 60.0f, 30.0f }, { 54.804f, 33.0f }, { 54.804f, 27.0f }, { 0.0f, 85.5f },
    { 171.0f, 85.5f }, { 171.0f, 94.5f }, { 0.0f, 94.5f }, { 180.0f, 90.0f },
    { 164.412f, 99.0f }, { 164.412f, 81.0f }, { 0.0f, 85.5f }, { 162.0f, 85.5f },
    { 162.0f, 94.5f }, { 0.0f, 94.5f }, { 171.0f, 99.0f }, { 171.0f, 81.0f },
    { 189.0f, 90.0f }, { 0.0f, 85.5f }, { 180.0f, 85.5f }, { 180.0f, 94.5f },
    { 0.0f, 94.5f }, { 132.189f, 122.486f }, { 177.189f, 86.486f }, { 177.189f, 93.514f },
    { 132.189f, 57.514f }, { 137.811f, 50.486f }, { 187.204f, 90.0f }, { 137.811f, 129.514f },
    { 0.0f, 29.5f }, { 58.0f, 29.5f }, { 58.0f, 30.5f }, { 0.0f, 30.5f },
    { 58.0f, 32.0f }, { 58.0f, 28.0f }, { 62.0f, 30.0f }, { 0.0f, 29.5f },
    { 60.0f, 29.5f }, { 60.0f, 30.5f }, { 0.0f, 30.5f }, { 57.188f, 31.61f },
    { 59.688f, 29.61f }, { 59.688f, 30.39f }, { 57.188f, 28.39f }, { 57.812f, 27.61f },
    { 60.8f, 30.0f }, { 57.812f, 32.39f }, { 0.0f, 29.5f }, { 58.0f, 29.5f },
    { 58.0f, 30.5f }, { 0.0f, 30.5f }, { 55.0f, 35.869f }, { 55.0f, 24.131f },
    { 63.803f, 30.0f }, { 61.445f, 29.168f }, { 61.445f, 30.832f }, { 55.445f, 26.832f },
    { 57.0f, 26.0f }, { 57.0f, 34.0f }, { 55.445f, 33.168f }, { 0.0f, 14.5f },
    { 232.0f, 14.5f }, { 232.0f, 15.5f }, { 0.0f, 15.5f }, { 240.0f, 15.0f },
    { 212.287f, 17.0f }, { 212.287f, 13.0f }, { 0.0f, 14.5f }, { 12.0f, 14.5f },
    { 12.0f, 15.5f }, { 0.0f, 15.5f }, { 16.0f, 14.5f }, { 28.0f, 14.5f },
    { 28.0f, 15.5f }, { 16.0f, 15.5f }, { 32.0f, 14.5f }, { 44.0f, 14.5f },
    { 44.0f, 15.5f }, { 32.0f, 15.5f }, { 48.0f, 14.5f }, { 60.0f, 14.5f },
    { 60.0f, 15.5f }, { 48.0f, 15.5f }, { 64.0f, 14.5f }, { 76.0f, 14.5f },
    { 76.0f, 15.5f }, { 64.0f, 15.5f }, { 80.0f, 14.5f }, { 92.0f, 14.5f },
    { 92.0f, 15.5f }, { 80.0f, 15.5f }, { 96.0f, 14.5f }, { 108.0f, 14.5f },
    { 108.0f, 15.5f }, { 96.0f, 15.5f }, { 112.0f, 14.5f }, { 124.0f, 14.5f },
    { 124.0f, 15.5f }, { 112.0f, 15.5f }, { 128.0f, 14.5f }, { 140.0f, 14.5f },
    { 140.0f, 15.5f }, { 128.0f, 15.5f }, { 144.0f, 14.5f }, { 156.0f, 14.5f },
    { 156.0f, 15.5f }, { 144.0f, 15.5f }, { 160.0f, 14.5f }, { 172.0f, 14.5f },
    { 172.0f, 15.5f }, { 160.0f, 15.5f }, { 176.0f, 14.5f }, { 188.0f, 14.5f },
    { 188.0f, 15.5f }, { 176.0f, 15.5f }, { 192.0f, 14.5f }, { 204.0f, 14.5f },
    { 204.0f, 15.5f }, { 192.0f, 15.5f }, { 208.0f, 14.5f }, { 220.0f, 14.5f },
    { 220.0f, 15.5f }, { 208.0f, 15.5f }, { 224.0f, 14.5f }, { 236.0f, 14.5f },
    { 236.0f, 15.5f }, { 224.0f, 15.5f }, { 0.0f, 15.5f }, { 0.45f, 15.5f },
    { 0.45f, 16.5f }, { 0.0f, 16.5f }, { 0.6f, 15.5f }, { 1.05f, 15.5f },
    { 1.05f, 16.5f }, { 0.6f, 16.5f }, { 1.2f, 15.5f }, { 1.65f, 15.5f },
    { 1.65f, 16.5f }, { 1.2f, 16.5f }, { 1.8f, 15.5f }, { 2.25f, 15.5f },
    { 2.25f, 16.5f }, { 1.8f, 16.5f }, { 2.4f, 15.5f }, { 2.85f, 15.5f },
    { 2.85f, 16.5f }, { 2.4f, 16.5f }, { 3.0f, 15.5f }, { 3.45f, 15.5f },
    { 3.45f, 16.5f }, { 3.0f, 16.5f }, { 3.6f, 15.5f }, { 4.0f, 15.5f },
    { 4.0f, 16.5f }, { 3.6f, 16.5f }, { 0.0f, 11.5f }, { 3.0f, 11.5f },
    { 3.0f, 12.5f }, { 0.0f, 12.5f }, { 4.0f, 11.5f }, { 7.0f, 11.5f },
    { 7.0f, 12.5f }, { 4.0f, 12.5f }, { 8.0f, 11.5f }, { 11.0f, 11.5f },
    { 11.0f, 12.5f }, { 8.0f, 12.5f }, { 12.0f, 11.5f }, { 15.0f, 11.5f },
    { 15.0f, 12.5f }, { 12.0f, 12.5f }, { 16.0f, 11.5f }, { 19.0f, 11.5f },
    { 19.0f, 12.5f }, { 16.0f, 12.5f }, { 20.0f, 11.5f }, { 23.0f, 11.5f },
    { 23.0f, 12.5f }, { 20.0f, 12.5f }, { 0.0f, 14.25f }, { 216.0f, 14.25f },
    { 216.0f, 15.75f }, { 0.0f, 15.75f }, { 224.0f, 17.0f }, { 224.0f, 13.0f },
    { 256.0f, 15.0f }, { 0.0f, 29.75f }, { 59.0f, 29.75f }, { 59.0f, 30.25f },
    { 0.0f, 30.25f }, { 60.0f, 30.0f }, { 56.536f, 32.0f }, { 56.536f, 28.0f },
    { 0.0f, 89.75f }, { 178.5f, 89.75f }, { 178.5f, 90.25f }, { 0.0f, 90.25f },
    { 180.0f, 90.0f }, { 176.536f, 92.0f }, { 176.536f, 88.0f }, { 0.0f, 89.75f },
    { 177.0f, 89.75f }, { 177.0f, 90.25f }, { 0.0f, 90.25f }, { 178.0f, 92.0f },
    { 178.0f, 88.0f }, { 182.0f, 90.0f }, { 0.0f, 89.75f }, { 180.0f, 89.75f },
    { 180.0f, 90.25f }, { 0.0f, 90.25f }, { 172.344f, 95.805f }, { 179.844f, 89.805f },
    { 179.844f, 90.195f }, { 172.344f, 84.195f }, { 172.656f, 83.805f }, { 180.4f, 90.0f },
    { 172.656f, 96.195f }, { 0.0f, 29.5f }, { 59.0f, 29.5f }, { 59.0f, 30.5f },
    { 0.0f, 30.5f }, { 60.0f, 30.0f }, { 56.536f, 32.0f }, { 56.536f, 28.0f },
    { 0.0f, 89.5f }, { 177.0f, 89.5f }, { 177.0f, 90.5f }, { 0.0f, 90.5f },
    { 180.0f, 90.0f }, { 174.804f, 93.0f }, { 174.804f, 87.0f }, { 0.0f, 89.5f },
    { 174.0f, 89.5f }, { 174.0f, 90.5f }, { 0.0f, 90.5f }, { 177.0f, 93.0f },
    { 177.0f, 87.0f }, { 183.0f, 90.0f }, { 0.0f, 89.5f }, { 180.0f, 89.5f },
    { 180.0f, 90.5f }, { 0.0f, 90.5f }, { 164.688f, 101.61f }, { 179.688f, 89.61f },
    { 179.688f, 90.39f }, { 164.688f, 78.39f }, { 165.312f, 77.61f }, { 180.8f, 90.0f },
    { 165.312f, 102.39f }, { 0.0f, 28.5f }, { 57.0f, 28.5f }, { 57.0f, 31.5f },
    { 0.0f, 31.5f }, { 60.0f, 30.0f }, { 54.804f, 33.0f }, { 54.804f, 27.0f },
    { 0.0f, 88.5f }, { 171.0f, 88.5f }, { 171.0f, 91.5f }, { 0.0f, 91.5f },
    { 180.0f, 90.0f }, { 164.412f, 99.0f }, { 164.412f, 81.0f }, { 0.0f, 88.5f },
    { 162.0f, 88.5f }, { 162.0f, 91.5f }, { 0.0f, 91.5f }, { 171.0f, 99.0f },
    { 171.0f, 81.0f }, { 189.0f, 90.0f }, { 0.0f, 88.5f }, { 180.0f, 88.5f },
    { 180.0f, 91.5f }, { 0.0f, 91.5f }, { 134.063f, 124.829f }, { 179.063f, 88.829f },
    { 179.063f, 91.171f }, { 134.063f, 55.171f }, { 135.937f, 52.829f }, { 182.401f, 90.0f },
    { 135.937f, 127.171f }, { 0.0f, 29.75f }, { 58.0f, 29.75f }, { 58.0f, 30.25f },
    { 0.0f, 30.25f }, { 58.0f, 32.0f }, { 58.0f, 28.0f }, { 62.0f, 30.0f },
    { 0.0f, 29.75f }, { 60.0f, 29.75f }, { 60.0f, 30.25f }, { 0.0f, 30.25f },
    { 57.344f, 31.805f }, { 59.844f, 29.805f }, { 59.844f, 30.195f }, { 57.344f, 28.195f },
    { 57.656f, 27.805f }, { 60.4f, 30.0f }, { 57.656f, 32.195f }, { 0.0f, 29.5f },
    { 58.0f, 29.5f }, { 58.0f, 30.5f }, { 0.0f, 30.5f }, { 55.0f, 35.869f },
    { 55.0f, 24.131f }, { 63.803f, 30.0f }, { 61.445f, 29.168f }, { 61.445f, 30.832f },
    { 55.445f, 26.832f }, { 57.0f, 26.0f }, { 57.0f, 34.0f }, { 55.445f, 33.168f },
    { 0.0f, 14.5f }, { 232.0f, 14.5f }, { 232.0f, 15.5f }, { 0.0f, 15.5f },
    { 240.0f, 15.0f }, { 212.287f, 17.0f }, { 212.287f, 13.0f }, { 0.0f, 14.5f },
    { 3.0f, 14.5f }, { 3.0f, 15.5f }, { 0.0f, 15.5f }, { 4.0f, 14.5f },
    { 7.0f, 14.5f }, { 7.0f, 15.5f }, { 4.0f, 15.5f }, { 8.0f, 14.5f },
    { 11.0f, 14.5f }, { 11.0f, 15.5f }, { 8.0f, 15.5f }, { 12.0f, 14.5f },
    { 15.0f, 14.5f }, { 15.0f, 15.5f }, { 12.0f, 15.5f }, { 16.0f, 14.5f },
    { 19.0f, 14.5f }, { 19.0f, 15.5f }, { 16.0f, 15.5f }, { 20.0f, 14.5f },
    { 23.0f, 14.5f }, { 23.0f, 15.5f }, { 20.0f, 15.5f }, { 24.0f, 14.5f },
    { 27.0f, 14.5f }, { 27.0f, 15.5f }, { 24.0f, 15.5f }, { 28.0f, 14.5f },
    { 31.0f, 14.5f }, { 31.0f, 15.5f }, { 28.0f, 15.5f }, { 32.0f, 14.5f },
    { 35.0f, 14.5f }, { 35.0f, 15.5f }, { 32.0f, 15.5f }, { 36.0f, 14.5f },
    { 39.0f, 14.5f }, { 39.0f, 15.5f }, { 36.0f, 15.5f }, { 40.0f, 14.5f },
    { 43.0f, 14.5f }, { 43.0f, 15.5f }, { 40.0f, 15.5f }, { 44.0f, 14.5f },
    { 47.0f, 14.5f }, { 47.0f, 15.5f }, { 44.0f, 15.5f }, { 48.0f, 14.5f },
    { 51.0f, 14.5f }, { 51.0f, 15.5f }, { 48.0f, 15.5f }, { 52.0f, 14.5f },
    { 55.0f, 14.5f }, { 55.0f, 15.5f }, { 52.0f, 15.5f }, { 56.0f, 14.5f },
    { 59.0f, 14.5f }, { 59.0f, 15.5f }, { 56.0f, 15.5f }, { 60.0f, 14.5f },
    { 63.0f, 14.5f }, { 63.0f, 15.5f }, { 60.0f, 15.5f }, { 64.0f, 14.5f },
    { 67.0f, 14.5f }, { 67.0f, 15.5f }, { 64.0f, 15.5f }, { 68.0f, 14.5f },
    { 71.0f, 14.5f }, { 71.0f, 15.5f }, { 68.0f, 15.5f }, { 72.0f, 14.5f },
    { 75.0f, 14.5f }, { 75.0f, 15.5f }, { 72.0f, 15.5f }, { 76.0f, 14.5f },
    { 79.0f, 14.5f }, { 79.0f, 15.5f }, { 76.0f, 15.5f }, { 80.0f, 14.5f },
    { 83.0f, 14.5f }, { 83.0f, 15.5f }, { 80.0f, 15.5f }, { 84.0f, 14.5f },
    { 87.0f, 14.5f }, { 87.0f, 15.5f }, { 84.0f, 15.5f }, { 88.0f, 14.5f },
    { 91.0f, 14.5f }, { 91.0f, 15.5f }, { 88.0f, 15.5f }, { 92.0f, 14.5f },
    { 95.0f, 14.5f }, { 95.0f, 15.5f }, { 92.0f, 15.5f }, { 96.0f, 14.5f },
    { 99.0f, 14.5f }, { 99.0f, 15.5f }, { 96.0f, 15.5f }, { 100.0f, 14.5f },
    { 103.0f, 14.5f }, { 103.0f, 15.5f }, { 100.0f, 15.5f }, { 104.0f, 14.5f },
    { 107.0f, 14.5f }, { 107.0f, 15.5f }, { 104.0f, 15.5f }, { 108.0f, 14.5f },
    { 111.0f, 14.5f }, { 111.0f, 15.5f }, { 108.0f, 15.5f }, { 112.0f, 14.5f },
    { 115.0f, 14.5f }, { 115.0f, 15.5f }, { 112.0f, 15.5f }, { 116.0f, 14.5f },
    { 119.0f, 14.5f }, { 119.0f, 15.5f }, { 116.0f, 15.5f }, { 120.0f, 14.5f },
    { 123.0f, 14.5f }, { 123.0f, 15.5f }, { 120.0f, 15.5f }, { 124.0f, 14.5f },
    { 127.0f, 14.5f }, { 127.0f, 15.5f }, { 124.0f, 15.5f }, { 128.0f, 14.5f },
    { 131.0f, 14.5f }, { 131.0f, 15.5f }, { 128.0f, 15.5f }, { 132.0f, 14.5f },
    { 135.0f, 14.5f }, { 135.0f, 15.5f }, { 132.0f, 15.5f }, { 136.0f, 14.5f },
    { 139.0f, 14.5f }, { 139.0f, 15.5f }, { 136.0f, 15.5f }, { 140.0f, 14.5f },
    { 143.0f, 14.5f }, { 143.0f, 15.5f }, { 140.0f, 15.5f }, { 144.0f, 14.5f },
    { 147.0f, 14.5f }, { 147.0f, 15.5f }, { 144.0f, 15.5f }, { 148.0f, 14.5f },
    { 151.0f, 14.5f }, { 151.0f, 15.5f }, { 148.0f, 15.5f }, { 152.0f, 14.5f },
    { 155.0f, 14.5f }, { 155.0f, 15.5f }, { 152.0f, 15.5f }, { 156.0f, 14.5f },
    { 159.0f, 14.5f }, { 159.0f, 15.5f }, { 156.0f, 15.5f }, { 160.0f, 14.5f },
    { 163.0f, 14.5f }, { 163.0f, 15.5f }, { 160.0f, 15.5f }, { 164.0f, 14.5f },
    { 167.0f, 14.5f }, { 167.0f, 15.5f }, { 164.0f, 15.5f }, { 168.0f, 14.5f },
    { 171.0f, 14.5f }, { 171.0f, 15.5f }, { 168.0f, 15.5f }, { 172.0f, 14.5f },
    { 175.0f, 14.5f }, { 175.0f, 15.5f }, { 172.0f, 15.5f }, { 176.0f, 14.5f },
    { 179.0f, 14.5f }, { 179.0f, 15.5f }, { 176.0f, 15.5f }, { 180.0f, 14.5f },
    { 183.0f, 14.5f }, { 183.0f, 15.5f }, { 180.0f, 15.5f }, { 184.0f, 14.5f },
    { 187.0f, 14.5f }, { 187.0f, 15.5f }, { 184.0f, 15.5f }, { 188.0f, 14.5f },
    { 191.0f, 14.5f }, { 191.0f, 15.5f }, { 188.0f, 15.5f }, { 192.0f, 14.5f },
    { 195.0f, 14.5f }, { 195.0f, 15.5f }, { 192.0f, 15.5f }, { 196.0f, 14.5f },
    { 199.0f, 14.5f }, { 199.0f, 15.5f }, { 196.0f, 15.5f }, { 200.0f, 14.5f },
    { 203.0f, 14.5f }, { 203.0f, 15.5f }, { 200.0f, 15.5f }, { 204.0f, 14.5f },
    { 207.0f, 14.5f }, { 207.0f, 15.5f }, { 204.0f, 15.5f }, { 208.0f, 14.5f },
    { 211.0f, 14.5f }, { 211.0f, 15.5f }, { 208.0f, 15.5f }, { 212.0f, 14.5f },
    { 215.0f, 14.5f }, { 215.0f, 15.5f }, { 212.0f, 15.5f }, { 216.0f, 14.5f },
    { 219.0f, 14.5f }, { 219.0f, 15.5f }, { 216.0f, 15.5f }, { 220.0f, 14.5f },
    { 223.0f, 14.5f }, { 223.0f, 15.5f }, { 220.0f, 15.5f }, { 224.0f, 14.5f },
    { 227.0f, 14.5f }, { 227.0f, 15.5f }, { 224.0f, 15.5f }, { 228.0f, 14.5f },
    { 231.0f, 14.5f }, { 231.0f, 15.5f }, { 228.0f, 15.5f }, { 232.0f, 14.5f },
    { 235.0f, 14.5f }, { 235.0f, 15.5f }, { 232.0f, 15.5f }, { 236.0f, 14.5f },
    { 239.0f, 14.5f }, { 239.0f, 15.5f }, { 236.0f, 15.5f }, { 0.0f, 15.85f },
    { 3.0f, 15.85f }, { 3.0f, 16.15f }, { 0.0f, 16.15f }, { 0.0f, 11.85f },
    { 3.0f, 11.85f }, { 3.0f, 12.15f }, { 0.0f, 12.15f }, { 4.0f, 11.85f },
    { 7.0f, 11.85f }, { 7.0f, 12.15f }, { 4.0f, 12.15f }, { 8.0f, 11.85f },
    { 11.0f, 11.85f }, { 11.0f, 12.15f }, { 8.0f, 12.15f }, { 12.0f, 11.85f },
    { 15.0f, 11.85f }, { 15.0f, 12.15f }, { 12.0f, 12.15f }, { 16.0f, 11.85f },
    { 19.0f, 11.85f }, { 19.0f, 12.15f }, { 16.0f, 12.15f }, { 20.0f, 11.85f },
    { 23.0f, 11.85f }, { 23.0f, 12.15f }, { 20.0f, 12.15f }, { 0.0f, 13.5f },
    { 216.0f, 13.5f }, { 216.0f, 16.5f }, { 0.0f, 16.5f }, { 224.0f, 17.0f },
    { 224.0f, 13.0f }, { 256.0f, 15.0f }, { 0.03f, 28.5f }, { 50.03f, 29.5f },
    { 49.97f, 32.5f }, { -0.03f, 31.5f }, { 47.129f, 31.871f }, { 49.129f, 28.129f },
    { 52.871f, 30.129f }, { 50.871f, 33.871f }, { -0.121f, 32.121f }, { -0.121f, 27.879f },
    { 4.121f, 27.879f }, { 4.121f, 32.121f }, { 0.03f, 28.5f }, { 50.03f, 29.5f },
    { 49.97f, 32.5f }, { -0.03f, 31.5f }, { 51.0f, 28.172f }, { 52.562f, 28.724f },
    { 53.381f, 30.438f }, { 52.828f, 32.0f }, { 52.276f, 33.562f }, { 50.562f, 34.381f },
    { 49.0f, 33.828f }, { 47.438f, 33.276f }, { 46.619f, 31.562f }, { 47.172f, 30.0f },
    { 47.724f, 28.438f }, { 49.438f, 27.619f }, { 51.0f, 28.172f }, { 2.0f, 27.0f },
    { 3.657f, 27.0f }, { 5.0f, 28.343f }, { 5.0f, 30.0f }, { 5.0f, 31.657f },
    { 3.657f, 33.0f }, { 2.0f, 33.0f }, { 0.343f, 33.0f }, { -1.0f, 31.657f },
    { -1.0f, 30.0f }, { -1.0f, 28.343f }, { 0.343f, 27.0f }, { 2.0f, 27.0f },
    { 0.03f, 28.5f }, { 50.03f, 29.5f }, { 49.97f, 32.5f }, { -0.03f, 31.5f },
    { 52.828f, 32.0f }, { 49.0f, 33.828f }, { 47.172f, 30.0f }, { 51.0f, 28.172f },
    { 5.0f, 30.0f }, { 2.0f, 33.0f }, { -1.0f, 30.0f }, { 2.0f, 27.0f },
    { 0.013f, 28.5f }, { 47.07f, 28.923f }, { 47.043f, 31.923f }, { -0.013f, 31.5f },
    { 50.0f, 31.0f }, { 44.324f, 32.944f }, { 45.478f, 27.056f }, { 2.0f, 30.0f },
    { -3.196f, 33.0f }, { -3.196f, 27.0f }, { -0.034f, 28.5f }, { 44.309f, 27.5f },
    { 44.377f, 30.5f }, { 0.034f, 31.5f }, { 46.172f, 32.828f }, { 48.172f, 27.172f },
    { 52.828f, 32.0f }, { -1.0f, 33.0f }, { -1.0f, 27.0f }, { 5.0f, 30.0f },
    { 0.03f, 28.5f }, { 50.03f, 29.5f }, { 49.97f, 32.5f }, { -0.03f, 31.5f },
    { 31.365f, 35.897f }, { 49.507f, 29.583f }, { 48.726f, 31.792f }, { 38.584f, 15.478f },
    { 41.132f, 13.894f }, { 52.264f, 31.8f }, { 32.351f, 38.73f }, { -13.937f, 40.829f },
    { 1.063f, 28.829f }, { 1.063f, 31.171f }, { -13.937f, 19.171f }, { -12.063f, 16.829f },
    { 4.401f, 30.0f }, { -12.063f, 43.171f }, { 0.03f, 28.5f }, { 50.03f, 29.5f },
    { 49.97f, 32.5f }, { -0.03f, 31.5f }, { 30.252f, 39.832f }, { 44.084f, 30.0f },
    { 34.252f, 16.168f }, { 58.874f, 32.5f }, { -16.0f, 42.0f }, { -4.0f, 30.0f },
    { -16.0f, 18.0f }, { 11.0f, 30.0f }, { 0.03f, 28.5f }, { 50.03f, 29.5f },
    { 49.97f, 32.5f }, { -0.03f, 31.5f }, { 40.389f, 35.963f }, { 41.722f, 24.037f },
    { 53.648f, 25.37f }, { 52.315f, 37.296f }, { -7.0f, 36.0f }, { -7.0f, 24.0f },
    { 5.0f, 24.0f }, { 5.0f, 36.0f }, { 1.496f, -0.107f }, { 1.746f, 3.393f },
    { 1.72f, 3.2f }, { 2.345f, 6.263f }, { 2.272f, 6.017f }, { 3.272f, 8.58f },
    { 3.168f, 8.364f }, { 4.418f, 10.489f }, { 4.227f, 10.233f }, { 5.727f, 11.858f },
    { 5.488f, 11.648f }, { 7.176f, 12.836f }, { 6.844f, 12.66f }, { 8.657f, 13.348f },
    { 8.323f, 13.263f }, { 10.198f, 13.513f }, { 9.802f, 13.513f }, { 11.677f, 13.263f },
    { 11.343f, 13.348f }, { 13.156f, 12.66f }, { 12.824f, 12.836f }, { 14.512f, 11.648f },
    { 14.273f, 11.858f }, { 15.773f, 10.233f }, { 15.582f, 10.489f }, { 16.832f, 8.364f },
    { 16.728f, 8.58f }, { 17.728f, 6.017f }, { 17.641f, 6.341f }, { 18.176f, 2.759f },
    { 21.143f, 3.202f }, { 20.584f, 6.951f }, { 19.479f, 9.782f }, { 18.086f, 12.149f },
    { 16.369f, 14.01f }, { 14.396f, 15.398f }, { 12.245f, 16.214f }, { 10.0f, 16.513f },
    { 7.755f, 16.214f }, { 5.604f, 15.398f }, { 3.631f, 14.01f }, { 1.914f, 12.149f },
    { 0.521f, 9.782f }, { -0.569f, 6.988f }, { -1.239f, 3.704f }, { -1.496f, 0.107f },
    { 20.0f, 0.0f }, { 22.391f, 5.503f }, { 16.43f, 4.822f }, { 3.0f, 28.5f },
    { 60.0f, 28.5f }, { 60.0f, 31.5f }, { 3.0f, 31.5f }, { 0.0f, 30.0f },
    { 5.196f, 27.0f }, { 5.196f, 33.0f }, { 1.496f, -0.107f }, { 1.746f, 3.393f },
    { 1.72f, 3.2f }, { 2.345f, 6.263f }, { 2.272f, 6.017f }, { 3.272f, 8.58f },
    { 3.168f, 8.364f }, { 4.418f, 10.489f }, { 4.227f, 10.233f }, { 5.727f, 11.858f },
    { 5.488f, 11.648f }, { 7.176f, 12.836f }, { 6.844f, 12.66f }, { 8.657f, 13.348f },
    { 8.323f, 13.263f }, { 10.198f, 13.513f }, { 9.802f, 13.513f }, { 11.677f, 13.263f },
    { 11.343f, 13.348f }, { 13.156f, 12.66f }, { 12.824f, 12.836f }, { 14.512f, 11.648f },
    { 14.273f, 11.858f }, { 15.773f, 10.233f }, { 15.582f, 10.489f }, { 16.832f, 8.364f },
    { 16.728f, 8.58f }, { 17.728f, 6.017f }, { 17.655f, 6.263f }, { 21.265f, -11.423f },
    { 22.31f, -11.28f }, { 21.069f, 6.092f }, { 18.076f, 5.878f }, { 18.254f, 3.393f },
    { 21.22f, 3.8f }, { 20.569f, 6.988f }, { 19.479f, 9.782f }, { 18.086f, 12.149f },
    { 16.369f, 14.01f }, { 14.396f, 15.398f }, { 12.245f, 16.214f }, { 10.0f, 16.513f },
    { 7.755f, 16.214f }, { 5.604f, 15.398f }, { 3.631f, 14.01f }, { 1.914f, 12.149f },
    { 0.521f, 9.782f }, { -0.569f, 6.988f }, { -1.239f, 3.704f }, { -1.496f, 0.107f },
    { 22.779f, 3.206f }, { 16.794f, 2.779f }, { 20.214f, -2.992f }, { 6.0f, 28.5f },
    { 60.0f, 28.5f }, { 60.0f, 31.5f }, { 6.0f, 31.5f }, { 3.0f, 27.0f },
    { 3.0f, 33.0f }, { -3.0f, 30.0f }, { 1.496f, -0.107f }, { 1.746f, 3.393f },
    { 1.72f, 3.2f }, { 2.345f, 6.263f }, { 2.272f, 6.017f }, { 3.272f, 8.58f },
    { 3.168f, 8.364f }, { 4.418f, 10.489f }, { 4.227f, 10.233f }, { 5.727f, 11.858f },
    { 5.488f, 11.648f }, { 7.176f, 12.836f }, { 6.844f, 12.66f }, { 8.657f, 13.348f },
    { 8.323f, 13.263f }, { 10.198f, 13.513f }, { 9.802f, 13.513f }, { 11.677f, 13.263f },
    { 11.343f, 13.348f }, { 13.156f, 12.66f }, { 12.824f, 12.836f }, { 14.512f, 11.648f },
    { 14.273f, 11.858f }, { 15.773f, 10.233f }, { 15.582f, 10.489f }, { 16.832f, 8.364f },
    { 16.728f, 8.58f }, { 17.728f, 6.017f }, { 17.639f, 6.36f }, { 18.264f, 1.781f },
    { 21.236f, 2.187f }, { 20.587f, 6.942f }, { 19.479f, 9.782f }, { 18.086f, 12.149f },
    { 16.369f, 14.01f }, { 14.396f, 15.398f }, { 12.245f, 16.214f }, { 10.0f, 16.513f },
    { 7.755f, 16.214f }, { 5.604f, 15.398f }, { 3.631f, 14.01f }, { 1.914f, 12.149f },
    { 0.521f, 9.782f }, { -0.569f, 6.988f }, { -1.239f, 3.704f }, { -1.496f, 0.107f },
    { 14.785f, 5.39f }, { 20.0f, 0.0f }, { 23.714f, 6.516f }, { 2.0f, 28.5f },
    { 60.0f, 28.5f }, { 60.0f, 31.5f }, { 2.0f, 31.5f }, { 6.0f, 34.5f },
    { 0.0f, 30.0f }, { 6.0f, 25.5f }, { 1.496f, -0.107f }, { 1.746f, 3.393f },
    { 1.72f, 3.2f }, { 2.345f, 6.263f }, { 2.272f, 6.017f }, { 3.272f, 8.58f },
    { 3.168f, 8.364f }, { 4.418f, 10.489f }, { 4.227f, 10.233f }, { 5.727f, 11.858f },
    { 5.488f, 11.648f }, { 7.176f, 12.836f }, { 6.844f, 12.66f }, { 8.657f, 13.348f },
    { 8.323f, 13.263f }, { 10.198f, 13.513f }, { 9.802f, 13.513f }, { 11.677f, 13.263f },
    { 11.343f, 13.348f }, { 13.156f, 12.66f }, { 12.824f, 12.836f }, { 14.512f, 11.648f },
    { 14.273f, 11.858f }, { 15.773f, 10.233f }, { 15.582f, 10.489f }, { 16.832f, 8.364f },
    { 16.728f, 8.58f }, { 17.728f, 6.017f }, { 17.655f, 6.263f }, { 18.28f, 3.2f },
    { 18.254f, 3.393f }, { 18.361f, 1.888f }, { 21.354f, 2.102f }, { 21.239f, 3.704f },
    { 20.569f, 6.988f }, { 19.479f, 9.782f }, { 18.086f, 12.149f }, { 16.369f, 14.01f },
    { 14.396f, 15.398f }, { 12.245f, 16.214f }, { 10.0f, 16.513f }, { 7.755f, 16.214f },
    { 5.604f, 15.398f }, { 3.631f, 14.01f }, { 1.914f, 12.149f }, { 0.521f, 9.782f },
    { -0.569f, 6.988f }, { -1.239f, 3.704f }, { -1.496f, 0.107f }, { 13.951f, 4.681f },
    { 20.178f, -2.494f }, { 25.322f, 5.493f }, { 22.8f, 7.118f }, { 18.739f, 0.812f },
    { 21.133f, 0.983f }, { 16.217f, 6.647f }, { 2.0f, 28.5f }, { 60.0f, 28.5f },
    { 60.0f, 31.5f }, { 2.0f, 31.5f }, { 5.1f, 35.7f }, { -2.5f, 30.0f },
    { 5.1f, 24.3f }, { 6.9f, 26.7f }, { 0.9f, 31.2f }, { 0.9f, 28.8f },
    { 6.9f, 33.3f }, { 3.0f, 28.5f }, { 57.0f, 28.5f }, { 57.0f, 31.5f },
    { 3.0f, 31.5f }, { 0.0f, 30.0f }, { 5.196f, 27.0f }, { 5.196f, 33.0f },
    { 60.0f, 30.0f }, { 54.804f, 33.0f }, { 54.804f, 27.0f }, { 0.0f, 28.5f },
    { 9.0f, 28.5f }, { 9.0f, 31.5f }, { 0.0f, 31.5f }, { 12.0f, 28.5f },
    { 21.0f, 28.5f }, { 21.0f, 31.5f }, { 12.0f, 31.5f }, { 24.0f, 28.5f },
    { 33.0f, 28.5f }, { 33.0f, 31.5f }, { 24.0f, 31.5f }, { 36.0f, 28.5f },
    { 45.0f, 28.5f }, { 45.0f, 31.5f }, { 36.0f, 31.5f }, { 48.0f, 28.5f },
    { 57.0f, 28.5f }, { 57.0f, 31.5f }, { 48.0f, 31.5f }, { 60.0f, 30.0f },
    { 54.804f, 33.0f }, { 54.804f, 27.0f }, { 0.0f, 3.5f }, { 3.0f, 3.5f },
    { 3.0f, 4.5f }, { 0.0f, 4.5f }, { 4.0f, 3.5f }, { 7.0f, 3.5f },
    { 7.0f, 4.5f }, { 4.0f, 4.5f }, { 0.0f, 28.5f }, { 60.0f, 28.5f },
    { 60.0f, 31.5f }, { 0.0f, 31.5f }, { 54.988f, 32.329f }, { 62.329f, 28.658f },
    { 62.329f, 31.342f }, { 56.329f, 28.342f }, { 57.671f, 25.658f }, { 63.671f, 28.658f },
    { 63.671f, 31.342f }, { 56.329f, 35.012f }, { -3.621f, -1.5f }, { 21.5f, -1.5f },
    { 21.5f, 23.621f }, { 21.061f, 18.939f }, { 18.5f, 20.0f }, { 18.5f, 0.0f },
    { 20.0f, 1.5f }, { 0.0f, 1.5f }, { 1.061f, -1.061f },
};

static GpCustomLineCap *CreateCap(INT Kind)
{
    static const GpPointF Joined[] = { { -1.0f, -1.0f }, { 0.0f, 1.0f }, { 1.0f, -1.0f } };
    GpCustomLineCap *Cap = NULL;
    GpPath *Path = NULL;
    GpStatus Status;

    if (Kind == ARROW_CAP || Kind == OPEN_ARROW_CAP)
    {
        Status = GdipCreateAdjustableArrowCap(2.0f, 3.0f, Kind == ARROW_CAP, (GpAdjustableArrowCap **)&Cap);
        ok(Status == Ok, "GdipCreateAdjustableArrowCap returned %d\n", Status);
        return Cap;
    }

    GdipCreatePath(FillModeAlternate, &Path);
    if (Kind == JOINED_CAP)
    {
        GdipAddPathLine2(Path, Joined, _countof(Joined));
        Status = GdipCreateCustomLineCap(NULL, Path, LineCapFlat, 0.0f, &Cap);
        GdipSetCustomLineCapStrokeJoin(Cap, LineJoinBevel);
        GdipSetCustomLineCapStrokeCaps(Cap, LineCapSquare, LineCapFlat);
    }
    else
    {
        INT Index = Kind - FILLED_CAP;

        GdipAddPathLine2(Path, Caps[Index].Points, Caps[Index].Count);
        if (Caps[Index].Close)
            GdipClosePathFigure(Path);
        Status = GdipCreateCustomLineCap(Caps[Index].Fill ? Path : NULL, Caps[Index].Fill ? NULL : Path, LineCapFlat,
                                         Caps[Index].Inset, &Cap);
        GdipSetCustomLineCapWidthScale(Cap, Caps[Index].Scale);
    }
    ok(Status == Ok, "GdipCreateCustomLineCap returned %d\n", Status);
    GdipDeletePath(Path);
    return Cap;
}

static void SetCap(GpPen *Pen, INT Kind, BOOL Start)
{
    GpCustomLineCap *Cap;

    if (Kind < FILLED_CAP)
    {
        if (Start)
            GdipSetPenStartCap(Pen, Kind);
        else
            GdipSetPenEndCap(Pen, Kind);
        return;
    }
    Cap = CreateCap(Kind);
    if (Start)
        GdipSetPenCustomStartCap(Pen, Cap);
    else
        GdipSetPenCustomEndCap(Pen, Cap);
    GdipDeleteCustomLineCap(Cap);
}

static void TestWidenPath(INT Case)
{
    static GpPointF Actual[512];
    INT Line = Cases[Case].Line, Count = -1, i, Worst = 0;
    const REAL *Scale = Scales[Cases[Case].Scale];
    REAL Distance = 0.0f;
    GpMatrix *Matrix = NULL;
    GpPath *Path = NULL;
    GpPen *Pen = NULL;
    GpStatus Status;

    GdipCreateMatrix2(Scale[0], 0.0f, 0.0f, Scale[1], 0.0f, 0.0f, &Matrix);
    Status = GdipCreatePen1(0xff000000, Cases[Case].Width, Cases[Case].Unit, &Pen);
    ok(Status == Ok, "%d %s: GdipCreatePen1 returned %d\n", Case, Cases[Case].Name, Status);
    SetCap(Pen, Cases[Case].StartCap, TRUE);
    SetCap(Pen, Cases[Case].EndCap, FALSE);
    if (Cases[Case].Dash)
        GdipSetPenDashStyle(Pen, DashStyleDash);

    GdipCreatePath(FillModeAlternate, &Path);
    if (Lines[Line].Bezier)
        GdipAddPathBeziers(Path, Lines[Line].Points, Lines[Line].Count);
    else
        GdipAddPathLine2(Path, Lines[Line].Points, Lines[Line].Count);
    if (Lines[Line].Close)
        GdipClosePathFigure(Path);

    Status = GdipWidenPath(Path, Pen, Matrix, FlatnessDefault);
    ok(Status == Ok, "%d %s: GdipWidenPath returned %d\n", Case, Cases[Case].Name, Status);
    GdipGetPointCount(Path, &Count);
#ifdef RECORD
    GdipGetPathPoints(Path, Actual, Count);
    printf("@%d", Case);
    for (i = 0; i < Count; i++)
        printf(" %.9g,%.9g", Actual[i].X, Actual[i].Y);
    printf("\n");
    (void)Distance; (void)Worst;
#else
    ok(Count == Cases[Case].Count, "%d %s: %d points, expected %d\n", Case, Cases[Case].Name, Count, Cases[Case].Count);
    if (Count == Cases[Case].Count && Count)
    {
        const GpPointF *Expected = Outlines + Cases[Case].First;

        GdipGetPathPoints(Path, Actual, Count);
        for (i = 0; i < Count; i++)
        {
            REAL Error = max(fabsf(Actual[i].X - Expected[i].X), fabsf(Actual[i].Y - Expected[i].Y));

            if (!(Error <= Distance))
            {
                Distance = Error;
                Worst = i;
            }
        }
        ok(Distance < 0.05f, "%d %s: point %d is (%.2f,%.2f), expected (%.2f,%.2f)\n", Case, Cases[Case].Name, Worst,
           Actual[Worst].X, Actual[Worst].Y, Expected[Worst].X, Expected[Worst].Y);
    }
#endif

    GdipDeletePath(Path);
    GdipDeletePen(Pen);
    GdipDeleteMatrix(Matrix);
}

static void TestClonedArrows(void)
{
    GpAdjustableArrowCap *Cap = NULL, *Clones[256];
    HANDLE Heaps[64];
    DWORD Count, Cloned, i;
    GpStatus Status;

    Status = GdipCreateAdjustableArrowCap(2.0f, 3.0f, FALSE, &Cap);
    ok(Status == Ok, "GdipCreateAdjustableArrowCap returned %d\n", Status);
    for (i = 0; i < _countof(Clones); i++)
    {
        Status = GdipCloneCustomLineCap((GpCustomLineCap *)Cap, (GpCustomLineCap **)&Clones[i]);
        if (Status != Ok)
            break;
    }
    ok(Status == Ok, "GdipCloneCustomLineCap returned %d\n", Status);
    Cloned = i;
    for (i = 0; i < Cloned; i++)
    {
        Status = GdipSetAdjustableArrowCapFillState(Clones[i], TRUE);
        if (Status == Ok)
            Status = GdipSetAdjustableArrowCapMiddleInset(Clones[i], 1.0f);
        if (Status != Ok)
            break;
    }
    ok(Status == Ok, "Filling the arrows returned %d\n", Status);

    Count = GetProcessHeaps(_countof(Heaps), Heaps);
    ok(Count != 0 && Count <= _countof(Heaps), "%lu heaps\n", Count);
    for (i = 0; i < min(Count, _countof(Heaps)); i++)
        ok(HeapValidate(Heaps[i], 0, NULL), "A heap is damaged\n");

    for (i = 0; i < Cloned; i++)
        GdipDeleteCustomLineCap((GpCustomLineCap *)Clones[i]);
    GdipDeleteCustomLineCap((GpCustomLineCap *)Cap);
}

START_TEST(WidenPath)
{
    struct GdiplusStartupInput Input = { 1 };
    ULONG_PTR Token;
    INT i;

    if (GdiplusStartup(&Token, &Input, NULL) != Ok)
    {
        skip("GdiplusStartup failed\n");
        return;
    }
    TestClonedArrows();
    for (i = 0; i < _countof(Cases); i++)
        TestWidenPath(i);
    GdiplusShutdown(Token);
}
