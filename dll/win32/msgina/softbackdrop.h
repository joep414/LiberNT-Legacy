/*
 * PROJECT:     LiberNT msgina.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Blurred background kept as a small grid and drawn at any size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define SOFT_BACKDROP_BLOCK 12
#define SOFT_BACKDROP_DIM   38011

typedef struct _SOFT_BACKDROP
{
    int Width;
    int Height;
    UINT32 *Pixels;
} SOFT_BACKDROP;

typedef struct _SOFT_COLUMN
{
    int Start;
    UINT32 Offset;
    int Red;
    int Green;
    int Blue;
} SOFT_COLUMN;

static void
SoftBackdropBlur(int *Channel, int *Scratch, int Width, int Height, int Radius)
{
    int x, y, i, Sum, Count;

    for (y = 0; y < Height; y++)
    {
        for (x = 0; x < Width; x++)
        {
            Sum = 0;
            Count = 0;
            for (i = max(-Radius, -x); i <= min(Radius, Width - 1 - x); i++)
            {
                Sum += Channel[y * Width + x + i];
                Count++;
            }
            Scratch[y * Width + x] = Sum / Count;
        }
    }
    for (y = 0; y < Height; y++)
    {
        for (x = 0; x < Width; x++)
        {
            Sum = 0;
            Count = 0;
            for (i = max(-Radius, -y); i <= min(Radius, Height - 1 - y); i++)
            {
                Sum += Scratch[(y + i) * Width + x];
                Count++;
            }
            Channel[y * Width + x] = Sum / Count;
        }
    }
}

static BOOL
SoftBackdropCreate(SOFT_BACKDROP *Soft, const UINT32 *Source, int Width, int Height)
{
    int SmallWidth = max(2, Width / SOFT_BACKDROP_BLOCK), SmallHeight = max(2, Height / SOFT_BACKDROP_BLOCK);
    SIZE_T Count = (SIZE_T)SmallWidth * SmallHeight, i;
    int *Channels, *Scratch, *Plane[3];
    int x, y, c, Pass;

    Soft->Width = SmallWidth;
    Soft->Height = SmallHeight;
    Soft->Pixels = (UINT32 *)HeapAlloc(GetProcessHeap(), 0, Count * sizeof(UINT32) + (SmallWidth + 1) * sizeof(SOFT_COLUMN));
    if (!Soft->Pixels)
        return FALSE;
    Channels = (int *)HeapAlloc(GetProcessHeap(), 0, Count * 4 * sizeof(int));
    if (!Channels)
    {
        HeapFree(GetProcessHeap(), 0, Soft->Pixels);
        Soft->Pixels = NULL;
        return FALSE;
    }
    for (c = 0; c < 3; c++)
        Plane[c] = Channels + c * Count;
    Scratch = Channels + 3 * Count;

    for (y = 0; y < SmallHeight; y++)
    {
        for (x = 0; x < SmallWidth; x++)
        {
            int Sum[3] = {0, 0, 0}, Samples = 0, sx, sy;

            for (sy = y * Height / SmallHeight; sy < (y + 1) * Height / SmallHeight; sy += 2)
            {
                for (sx = x * Width / SmallWidth; sx < (x + 1) * Width / SmallWidth; sx += 2)
                {
                    UINT32 Pixel = Source[sy * Width + sx];

                    Sum[0] += (Pixel >> 16) & 0xFF;
                    Sum[1] += (Pixel >> 8) & 0xFF;
                    Sum[2] += Pixel & 0xFF;
                    Samples++;
                }
            }
            for (c = 0; c < 3; c++)
                Plane[c][y * SmallWidth + x] = Samples ? Sum[c] / Samples : 0;
        }
    }
    for (Pass = 0; Pass < 3; Pass++)
    {
        for (c = 0; c < 3; c++)
            SoftBackdropBlur(Plane[c], Scratch, SmallWidth, SmallHeight, 2);
    }
    for (i = 0; i < Count; i++)
        Soft->Pixels[i] = ((UINT32)Plane[0][i] << 16) | ((UINT32)Plane[1][i] << 8) | (UINT32)Plane[2][i];

    HeapFree(GetProcessHeap(), 0, Channels);
    return TRUE;
}

static void
SoftBackdropFree(SOFT_BACKDROP *Soft)
{
    if (Soft->Pixels)
        HeapFree(GetProcessHeap(), 0, Soft->Pixels);
    Soft->Pixels = NULL;
}

static __inline int
SoftBackdropBlend(UINT32 Top, UINT32 Bottom, UINT32 Share, int Shift)
{
    UINT32 Value = ((Top >> Shift) & 0xFF) * (4096 - Share) + ((Bottom >> Shift) & 0xFF) * Share;

    return (int)(((Value >> 4) * SOFT_BACKDROP_DIM) >> 16);
}

static __inline int
SoftBackdropPart(int Difference, UINT32 Share)
{
    return Difference < 0 ? -(int)(((UINT32)-Difference * Share) >> 16) : (int)(((UINT32)Difference * Share) >> 16);
}

static void
SoftBackdropDraw(const SOFT_BACKDROP *Soft, UINT32 *Target, int Width, int Height)
{
    SOFT_COLUMN *Columns = (SOFT_COLUMN *)(Soft->Pixels + (SIZE_T)Soft->Width * Soft->Height);
    UINT32 Step = (UINT32)min((ULONGLONG)65535, ((ULONGLONG)Soft->Width << 16) / Width);
    int Last = Soft->Width - 1, x, y, i;

    ASSERT(Soft->Pixels && Width > 0 && Height > 0);
    for (i = 0; i <= Last; i++)
    {
        ULONGLONG Center = (ULONGLONG)(2 * i + 1) * Width;
        ULONGLONG Start = Center > (ULONGLONG)Soft->Width ?
                          (Center - Soft->Width + 2 * Soft->Width - 1) / (2 * Soft->Width) : 0;

        Columns[i].Start = (int)min((ULONGLONG)Width, Start);
        Columns[i].Offset = (UINT32)min((ULONGLONG)65535,
                                        (((2 * Start + 1) * Soft->Width - min(Center, (2 * Start + 1) * Soft->Width)) << 16) /
                                        (2 * (ULONGLONG)Width));
    }

    for (y = 0; y < Height; y++)
    {
        ULONGLONG Place = (ULONGLONG)(2 * y + 1) * Soft->Height;
        UINT32 Row = Place > (ULONGLONG)Height ? (UINT32)(((Place - Height) << 12) / (2 * (ULONGLONG)Height)) : 0;
        int Line = min(Soft->Height - 1, (int)(Row >> 12));
        const UINT32 *Top = Soft->Pixels + (SIZE_T)Line * Soft->Width;
        const UINT32 *Bottom = Line < Soft->Height - 1 ? Top + Soft->Width : Top;
        UINT32 Pixel;

        for (i = 0; i <= Last; i++)
        {
            Columns[i].Red = SoftBackdropBlend(Top[i], Bottom[i], Row & 0xFFF, 16);
            Columns[i].Green = SoftBackdropBlend(Top[i], Bottom[i], Row & 0xFFF, 8);
            Columns[i].Blue = SoftBackdropBlend(Top[i], Bottom[i], Row & 0xFFF, 0);
        }

        Pixel = ((UINT32)(Columns[0].Red & 0xFF00) << 8) | (Columns[0].Green & 0xFF00) | (Columns[0].Blue >> 8);
        for (x = Columns[0].Start; x > 0; x--)
            *Target++ = Pixel;
        for (i = 0; i < Last; i++)
        {
            const SOFT_COLUMN *From = &Columns[i];
            int Red = From[1].Red - From->Red, Green = From[1].Green - From->Green, Blue = From[1].Blue - From->Blue;
            UINT32 RedBlue = ((UINT32)(From->Red + SoftBackdropPart(Red, From->Offset)) << 16) +
                             (UINT32)(From->Blue + SoftBackdropPart(Blue, From->Offset));
            UINT32 GreenOnly = (UINT32)(From->Green + SoftBackdropPart(Green, From->Offset));
            UINT32 RedBlueStep = ((UINT32)SoftBackdropPart(Red, Step) << 16) + (UINT32)SoftBackdropPart(Blue, Step);
            UINT32 GreenStep = (UINT32)SoftBackdropPart(Green, Step);

            for (x = From[1].Start - From->Start; x > 0; x--)
            {
                *Target++ = ((RedBlue >> 8) & 0x00FF00FF) | (GreenOnly & 0x0000FF00);
                RedBlue += RedBlueStep;
                GreenOnly += GreenStep;
            }
        }
        Pixel = ((UINT32)(Columns[Last].Red & 0xFF00) << 8) | (Columns[Last].Green & 0xFF00) | (Columns[Last].Blue >> 8);
        for (x = Width - Columns[Last].Start; x > 0; x--)
            *Target++ = Pixel;
    }
}
