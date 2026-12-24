/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for ExtCeateRegion
 * PROGRAMMERS:     Timo Kreuzer
 */

#include "precomp.h"

#include <math.h>

VOID
InitXFORM(
    PXFORM pxform,
    FLOAT eM11,
    FLOAT eM12,
    FLOAT eM21,
    FLOAT eM22,
    FLOAT eDx,
    FLOAT eDy)
{
    pxform->eM11 = eM11;
    pxform->eM12 = eM12;
    pxform->eM21 = eM21;
    pxform->eM22 = eM22;
    pxform->eDx = eDx;
    pxform->eDy = eDy;
}

#if 0
void Test_ExtCreateRegion_Parameters()
{
    hrgn = ExtCreateRegion(NULL, 1, pRgnData);
    ok(hrgn != NULL, "ExtCreateRegion failed\n");
}
#endif // 0

#define CheckRect(prect, _left, _top, _right, _bottom) \
do { \
    ok(((prect)->left == _left) && ((prect)->top == _top) && \
       ((prect)->right == _right) && ((prect)->bottom == _bottom), \
       "Region does not match, expected (%d,%d,%d,%d) got (%ld,%ld,%ld,%ld)\n", \
       _left, _top, _right, _bottom, \
       (prect)->left, (prect)->top, (prect)->right, (prect)->bottom); \
} while (0)

#define CheckRectRegion(hrgn, _left, _top, _right, _bottom) \
do { \
    HRGN hrgnTemp = CreateRectRgn(_left, _top, _right, _bottom); \
    RECT rcTemp; \
    ok(GetRgnBox(hrgn, &rcTemp) == SIMPLEREGION, "Region is not SIMPLEREGION\n"); \
    CheckRect(&rcTemp, _left, _top, _right, _bottom); \
    ok(EqualRgn(hrgn, hrgnTemp), "Region does not match\n"); \
    DeleteObject(hrgnTemp); \
} while (0)

void Test_ExtCreateRegion_Transform()
{
    struct
    {
        RGNDATA rgndata;
        CHAR data[sizeof(RECT) - 1];
    } RgnDataBuffer;
    PRECT prect = (PRECT)&RgnDataBuffer.rgndata.Buffer;
    const RGNDATA *pRgnData = (const RGNDATA *)&RgnDataBuffer;
    XFORM xform;
    FLOAT eAngle;
    HRGN hrgn;
    RECT rcTemp;

    RgnDataBuffer.rgndata.rdh.dwSize = sizeof(RGNDATAHEADER);
    RgnDataBuffer.rgndata.rdh.iType = RDH_RECTANGLES;
    RgnDataBuffer.rgndata.rdh.nCount = 1;
    RgnDataBuffer.rgndata.rdh.nRgnSize = sizeof(RGNDATAHEADER) + sizeof(RECT);
    RgnDataBuffer.rgndata.rdh.rcBound.left = 0;
    RgnDataBuffer.rgndata.rdh.rcBound.top = 0;
    RgnDataBuffer.rgndata.rdh.rcBound.right = 10;
    RgnDataBuffer.rgndata.rdh.rcBound.bottom = 10;
    prect->left = 0;
    prect->top = 0;
    prect->right = 10;
    prect->bottom = 10;

    SetRectEmpty(&RgnDataBuffer.rgndata.rdh.rcBound);

    hrgn = ExtCreateRegion(NULL, sizeof(RgnDataBuffer), pRgnData);
    ok(hrgn != NULL, "ExtCreateRegion failed with without transform\n");
    CheckRectRegion(hrgn, 0, 0, 10, 10);

    InitXFORM(&xform, 1., 0., 0., 1., 0., 0.);
    hrgn = ExtCreateRegion(&xform, sizeof(RgnDataBuffer), pRgnData);
    ok(hrgn != NULL, "ExtCreateRegion failed with identity transform\n");
    CheckRectRegion(hrgn, 0, 0, 10, 10);

    InitXFORM(&xform, 1., 0., 0., 1., 10., 10.);
    hrgn = ExtCreateRegion(&xform, sizeof(RgnDataBuffer), pRgnData);
    ok(hrgn != NULL, "ExtCreateRegion failed with offset transform\n");
    CheckRectRegion(hrgn, 10, 10, 20, 20);

    InitXFORM(&xform, 2.5, 0., 0., 1.5, 0., 0.);
    hrgn = ExtCreateRegion(&xform, sizeof(RgnDataBuffer), pRgnData);
    ok(hrgn != NULL, "ExtCreateRegion failed with scaling transform\n");
    CheckRectRegion(hrgn, 0, 0, 25, 15);

    InitXFORM(&xform, 2.5, 0., 0., 1.5, 20., 40.);
    hrgn = ExtCreateRegion(&xform, sizeof(RgnDataBuffer), pRgnData);
    ok(hrgn != NULL, "ExtCreateRegion failed with scaling+offset transform\n");
    CheckRectRegion(hrgn, 20, 40, 45, 55);

    InitXFORM(&xform, 1., 10., 0., 1., 0., 0.);
    hrgn = ExtCreateRegion(&xform, sizeof(RgnDataBuffer), pRgnData);
    ok(hrgn != NULL, "ExtCreateRegion failed with shearing transform\n");
    ok(GetRgnBox(hrgn, &rcTemp) == COMPLEXREGION, "not a complex region\n");
    CheckRect(&rcTemp, 0, 1, 10, 101);

    eAngle = 23.6f;
    InitXFORM(&xform, cosf(eAngle), -sinf(eAngle), sinf(eAngle), cosf(eAngle), 10., 10.);
    hrgn = ExtCreateRegion(&xform, sizeof(RgnDataBuffer), pRgnData);
    ok(hrgn != NULL, "ExtCreateRegion failed with rotating transform\n");
    CheckRectRegion(hrgn, 0, 10, 10, 20);

}

static
void
Test_ExtCreateRegion_Count(void)
{
    struct
    {
        RGNDATAHEADER rdh;
        RECT Rects[1];
    } Data;
    HRGN hrgn;

    ZeroMemory(&Data, sizeof(Data));
    Data.rdh.dwSize = sizeof(RGNDATAHEADER);
    Data.rdh.iType = RDH_RECTANGLES;
    Data.rdh.nCount = 0x10000000;
    SetRect(&Data.Rects[0], 0, 0, 10, 10);
    hrgn = ExtCreateRegion(NULL, sizeof(Data), (LPRGNDATA)&Data);
    ok(hrgn == NULL, "ExtCreateRegion accepted %lu rects in %lu bytes\n", Data.rdh.nCount, (ULONG)sizeof(Data));
    if (hrgn)
        DeleteObject(hrgn);
}

typedef struct
{
    RGNDATAHEADER rdh;
    RECT Rects[512];
} RECT_LIST;

static
HRGN
CreateRegionFromList(
    RECT_LIST *pList,
    ULONG cRects)
{
    ZeroMemory(&pList->rdh, sizeof(pList->rdh));
    pList->rdh.dwSize = sizeof(RGNDATAHEADER);
    pList->rdh.iType = RDH_RECTANGLES;
    pList->rdh.nCount = cRects;
    pList->rdh.nRgnSize = cRects * sizeof(RECT);
    return ExtCreateRegion(NULL, sizeof(RGNDATAHEADER) + cRects * sizeof(RECT), (LPRGNDATA)pList);
}

static
void
CheckRegionRects(
    PCSTR pszName,
    HRGN hrgn,
    const RECT *prcExpected,
    ULONG cExpected)
{
    static RECT_LIST Data;
    RECT rcBound, rcBox;
    ULONG i, cbData;

    ok(hrgn != NULL, "%s: no region\n", pszName);
    if (!hrgn)
        return;

    cbData = GetRegionData(hrgn, 0, NULL);
    ok(cbData == sizeof(RGNDATAHEADER) + cExpected * sizeof(RECT), "%s: %lu bytes, expected %lu rects\n",
       pszName, cbData, cExpected);
    if (cbData <= sizeof(Data))
    {
        ok(GetRegionData(hrgn, sizeof(Data), (LPRGNDATA)&Data) == cbData, "%s: GetRegionData failed\n", pszName);
        SetRectEmpty(&rcBound);
        for (i = 0; i < cExpected; i++)
            UnionRect(&rcBound, &rcBound, &prcExpected[i]);
        ok(GetRgnBox(hrgn, &rcBox) == (cExpected > 1 ? COMPLEXREGION : cExpected ? SIMPLEREGION : NULLREGION),
           "%s: wrong complexity\n", pszName);
        ok(EqualRect(&rcBox, &rcBound), "%s: box is %s\n", pszName, wine_dbgstr_rect(&rcBox));
        for (i = 0; i < min(cExpected, Data.rdh.nCount); i++)
        {
            if (!EqualRect(&Data.Rects[i], &prcExpected[i]))
                break;
        }
        ok(i == cExpected, "%s: rect %lu is %s\n", pszName, i, wine_dbgstr_rect(&Data.Rects[i]));
    }
    DeleteObject(hrgn);
}

static
void
Test_ExtCreateRegion_Rects(void)
{
    static const RECT arcBands[] = {{0, 0, 5, 2}, {10, 0, 15, 2}, {0, 2, 5, 7}, {10, 2, 15, 7}, {0, 9, 5, 11}};
    static const RECT arcBandsMerged[] = {{0, 0, 5, 7}, {10, 0, 15, 7}, {0, 9, 5, 11}};
    static const RECT arcTouching[] = {{0, 0, 5, 2}, {5, 0, 9, 2}, {20, 0, 25, 2}};
    static const RECT arcTouchingMerged[] = {{0, 0, 9, 2}, {20, 0, 25, 2}};
    static const RECT arcTouchingBands[] = {{0, 0, 9, 2}, {0, 2, 4, 6}, {4, 2, 9, 6}};
    static const RECT arcTouchingBandsMerged[] = {{0, 0, 9, 6}};
    static const RECT arcOverlap[] = {{0, 0, 10, 10}, {5, 5, 15, 15}};
    static const RECT arcOverlapSplit[] = {{0, 0, 10, 5}, {0, 5, 15, 10}, {5, 10, 15, 15}};
    static const RECT arcUneven[] = {{0, 0, 5, 4}, {10, 0, 15, 8}};
    static const RECT arcUnevenSplit[] = {{0, 0, 5, 4}, {10, 0, 15, 4}, {10, 4, 15, 8}};
    static const RECT arcEmpty[] = {{0, 0, 5, 4}, {7, 0, 7, 4}, {9, 3, 12, 3}, {10, 0, 15, 4}};
    static const RECT arcEmptyDropped[] = {{0, 0, 5, 4}, {10, 0, 15, 4}};
    static const struct
    {
        PCSTR pszName;
        const RECT *prcRects;
        ULONG cRects;
        const RECT *prcExpected;
        ULONG cExpected;
    } Tests[] =
    {
        { "equal bands", arcBands, _countof(arcBands), arcBandsMerged, _countof(arcBandsMerged) },
        { "touching rects", arcTouching, _countof(arcTouching), arcTouchingMerged, _countof(arcTouchingMerged) },
        { "touching rects and bands", arcTouchingBands, _countof(arcTouchingBands),
          arcTouchingBandsMerged, _countof(arcTouchingBandsMerged) },
        { "overlapping rects", arcOverlap, _countof(arcOverlap), arcOverlapSplit, _countof(arcOverlapSplit) },
        { "uneven band", arcUneven, _countof(arcUneven), arcUnevenSplit, _countof(arcUnevenSplit) },
        { "empty rects", arcEmpty, _countof(arcEmpty), arcEmptyDropped, _countof(arcEmptyDropped) },
        { "one empty rect", &arcEmpty[1], 1, NULL, 0 },
        { "no rects", NULL, 0, NULL, 0 },
    };
    static RECT_LIST Sorted, List;
    HRGN ahrgn[16];
    ULONG i, j;

    for (i = 0; i < _countof(Sorted.Rects); i++)
    {
        INT x = (i % 16) * 4 + (i / 16) % 2, y = 100 + i / 16;

        SetRect(&Sorted.Rects[i], x, y, x + 2, y + 1);
    }

    /* Leave their rects in the memory that the next regions of the same size get. */
    for (j = 0; j < _countof(ahrgn); j++)
        ahrgn[j] = CreateRegionFromList(&Sorted, _countof(Sorted.Rects));
    for (j = 0; j < _countof(ahrgn); j++)
        DeleteObject(ahrgn[j]);

    for (i = 0; i < _countof(List.Rects); i++)
    {
        List.Rects[i] = Sorted.Rects[i];
        OffsetRect(&List.Rects[i], 1000, 1000);
    }
    CheckRegionRects("sorted rects", CreateRegionFromList(&List, _countof(List.Rects)),
                     List.Rects, _countof(List.Rects));

    for (i = 0; i < _countof(List.Rects); i++)
        List.Rects[i] = Sorted.Rects[_countof(List.Rects) - 1 - i];
    CheckRegionRects("reversed rects", CreateRegionFromList(&List, _countof(List.Rects)),
                     Sorted.Rects, _countof(Sorted.Rects));

    ZeroMemory(List.Rects, sizeof(List.Rects));
    CheckRegionRects("only empty rects", CreateRegionFromList(&List, _countof(List.Rects)), NULL, 0);

    for (i = 0; i < _countof(Tests); i++)
    {
        for (j = 0; j < Tests[i].cRects; j++)
            List.Rects[j] = Tests[i].prcRects[j];
        CheckRegionRects(Tests[i].pszName, CreateRegionFromList(&List, Tests[i].cRects),
                         Tests[i].prcExpected, Tests[i].cExpected);
    }
}

START_TEST(ExtCreateRegion)
{
    Test_ExtCreateRegion_Transform();
    Test_ExtCreateRegion_Rects();
    Test_ExtCreateRegion_Count();
}

