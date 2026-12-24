/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Which part of a dropdown menu or of the page is in view
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* A drop-down list is at most 504 effective pixels high: 15 items and the space around them */
#define SETTINGS_MENU_ROWS 15

/* Items that fit in the room below or above the choice. The menu opens below unless there is more room above */
static __inline int
SettingsMenuRows(int Count, int Below, int Above, int RowHeight, int *OpensAbove)
{
    int Wanted = Count < SETTINGS_MENU_ROWS ? Count : SETTINGS_MENU_ROWS, Room, Rows;

    *OpensAbove = Wanted * RowHeight > Below && Above > Below;
    Room = *OpensAbove ? Above : Below;
    Rows = Room / RowHeight;
    if (Rows > Wanted)
        Rows = Wanted;
    return Rows > 1 ? Rows : 1;
}

static __inline int
SettingsMenuClampTop(int Top, int Count, int Rows)
{
    if (Top > Count - Rows)
        Top = Count - Rows;
    return Top > 0 ? Top : 0;
}

/* The first item in view after a move that brings an item into view */
static __inline int
SettingsMenuReveal(int Top, int Item, int Count, int Rows)
{
    if (Item >= 0 && Item < Top)
        Top = Item;
    else if (Item >= Top + Rows)
        Top = Item - Rows + 1;
    return SettingsMenuClampTop(Top, Count, Rows);
}

/* The thumb of the scroll bar, in pixels from the start of its track */
static __inline int
SettingsMenuThumb(int Top, int Count, int Rows, int Track, int Least, int *Length)
{
    *Length = Track * Rows / Count;
    if (*Length < Least)
        *Length = Least;
    if (*Length > Track)
        *Length = Track;
    return Count > Rows ? (Track - *Length) * Top / (Count - Rows) : 0;
}

/* The first item in view when the thumb is dragged to a place in its track */
static __inline int
SettingsMenuTopFromThumb(int Offset, int Count, int Rows, int Track, int Length)
{
    int Travel = Track - Length;

    if (Travel <= 0 || Offset <= 0)
        return 0;
    return SettingsMenuClampTop((Offset * (Count - Rows) + Travel / 2) / Travel, Count, Rows);
}

/* How far the page moves for the time since its last move. It covers a third of the way every 15 ms, so that a
 * machine that paints slowly makes fewer and longer moves instead of taking longer to arrive */
static __inline int
SettingsScrollStep(int Distance, unsigned int Elapsed, int Snap)
{
    int Left = Distance;
    unsigned int Steps = Elapsed / 15;

    do
    {
        if (Left >= -Snap && Left <= Snap)
            return Distance;
        Left -= Left / 3 ? Left / 3 : (Left > 0 ? 1 : -1);
    } while (Steps-- > 1);
    return Distance - Left;
}
