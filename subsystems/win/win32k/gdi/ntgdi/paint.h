#pragma once

BOOL APIENTRY FillSolid (SURFOBJ* Surface, RECTL* Dimensions, ULONG iColor);
BOOL FASTCALL IntFillPolygon(PDC dc, SURFACE *psurf, BRUSHOBJ *BrushObj,
    CONST PPOINT Points, int Count, RECTL DestRect, POINTL *BrushOrigin, BYTE jFillMode, BYTE jROP2);
BOOL FASTCALL IntPolygon(HDC,POINT *,int);
