/*
 * PROJECT:     LiberNT user32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reduce a wallpaper to the colors of a palette screen
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include "wallpaperdither.h"

/* The nearest palette entry is kept per cell of 8 levels a channel, plus one; 0 is a cell not looked up yet.
   The cells reach past black and white, where the carried error still has to tell the colors apart. */
#define CELL_MARGIN 32
#define CELL_LEVELS ((256 + 2 * CELL_MARGIN) / 8)
#define CELL_COUNT (CELL_LEVELS * CELL_LEVELS * CELL_LEVELS)
#define CELL_CENTER(Level) ((LONG)(Level) * 8 + 4 - CELL_MARGIN)

static
ULONG
UserCellLevel(
    _In_ LONG Value)
{
    return (ULONG)(min(max(Value, -CELL_MARGIN), 255 + CELL_MARGIN) + CELL_MARGIN) / 8;
}

static
ULONG
UserColorCell(
    _In_ LONG Red,
    _In_ LONG Green,
    _In_ LONG Blue)
{
    return (UserCellLevel(Red) * CELL_LEVELS + UserCellLevel(Green)) * CELL_LEVELS + UserCellLevel(Blue);
}

static
USHORT
UserFindCellColor(
    _In_reads_(256) const PALETTEENTRY *Palette,
    _In_ ULONG Cell)
{
    LONG Red = CELL_CENTER(Cell / (CELL_LEVELS * CELL_LEVELS));
    LONG Green = CELL_CENTER(Cell / CELL_LEVELS % CELL_LEVELS);
    LONG Blue = CELL_CENTER(Cell % CELL_LEVELS);
    LONG Distance, BestDistance = MAXLONG;
    LONG DeltaRed, DeltaGreen, DeltaBlue;
    USHORT i, Best = 0;

    for (i = 0; i < 256; i++)
    {
        DeltaRed = Palette[i].peRed - Red;
        DeltaGreen = Palette[i].peGreen - Green;
        DeltaBlue = Palette[i].peBlue - Blue;
        Distance = DeltaRed * DeltaRed + DeltaGreen * DeltaGreen + DeltaBlue * DeltaBlue;
        if (Distance < BestDistance)
        {
            BestDistance = Distance;
            Best = i;
        }
    }
    return Best + 1;
}

/* Floyd-Steinberg error diffusion, every other row from right to left. Source is 32 bpp and stays as it is. */
BOOL
UserDitherWallpaper(
    _In_reads_bytes_(Height * Stride) const BYTE *Source,
    _In_ LONG Stride,
    _In_ LONG Width,
    _In_ LONG Height,
    _In_reads_(256) const PALETTEENTRY *Palette,
    _Out_writes_bytes_(Height * TargetStride) BYTE *Target,
    _In_ LONG TargetStride)
{
    SIZE_T RowSize = ((SIZE_T)Width + 2) * 3 * sizeof(SHORT);
    PUSHORT Cells;
    PSHORT Current, Next, Swap;
    LONG x, y, i, Step, Value[3], Error;
    ULONG Cell;

    /* One more pixel at both ends of the error rows takes what falls off the picture */
    Cells = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, CELL_COUNT * sizeof(USHORT) + 2 * RowSize);
    if (!Cells)
        return FALSE;
    Current = (PSHORT)(Cells + CELL_COUNT);
    Next = Current + RowSize / sizeof(SHORT);

    /* A color of the palette stays plain; the first of several in a cell wins */
    for (i = 255; i >= 0; i--)
        Cells[UserColorCell(Palette[i].peRed, Palette[i].peGreen, Palette[i].peBlue)] = (USHORT)(i + 1);

    for (y = 0; y < Height; y++)
    {
        Step = (y & 1) ? -1 : 1;
        for (x = (y & 1) ? Width - 1 : 0; x >= 0 && x < Width; x += Step)
        {
            const BYTE *Pixel = Source + (SIZE_T)y * Stride + (SIZE_T)x * 4;
            PSHORT Ahead = Current + (x + 1 + Step) * 3;
            PSHORT Below = Next + (x + 1) * 3;
            const PALETTEENTRY *Color;

            /* Blue, green, red; the errors are kept in sixteenths */
            for (i = 0; i < 3; i++)
                Value[i] = Pixel[i] + ((Current[(x + 1) * 3 + i] + 8) >> 4);

            Cell = UserColorCell(Value[2], Value[1], Value[0]);
            if (!Cells[Cell])
                Cells[Cell] = UserFindCellColor(Palette, Cell);
            Target[(SIZE_T)y * TargetStride + x] = (BYTE)(Cells[Cell] - 1);
            Color = &Palette[Cells[Cell] - 1];
            Value[0] -= Color->peBlue;
            Value[1] -= Color->peGreen;
            Value[2] -= Color->peRed;

            for (i = 0; i < 3; i++)
            {
                Error = min(max(Value[i], -255), 255);
                Ahead[i] += (SHORT)(Error * 7);
                Below[i - Step * 3] += (SHORT)(Error * 3);
                Below[i] += (SHORT)(Error * 5);
                Below[i + Step * 3] += (SHORT)Error;
            }
        }
        Swap = Current;
        Current = Next;
        Next = Swap;
        ZeroMemory(Next, RowSize);
    }

    HeapFree(GetProcessHeap(), 0, Cells);
    return TRUE;
}
