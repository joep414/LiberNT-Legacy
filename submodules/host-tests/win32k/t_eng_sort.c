/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     EngSort takes the item count before the item size, as winddi.h declares it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/sort.c"
#include <hostrt.h>

typedef struct _SORT_ITEM
{
    ULONG Key;
    UCHAR Tag[12];
} SORT_ITEM;

static int __cdecl CompareItems(const void *First, const void *Second)
{
    ULONG a = ((const SORT_ITEM *)First)->Key, b = ((const SORT_ITEM *)Second)->Key;

    return a < b ? -1 : a > b;
}

static VOID Fill(SORT_ITEM *Item, ULONG Key)
{
    Item->Key = Key;
    memset(Item->Tag, (int)Key, sizeof(Item->Tag));
}

static BOOL Intact(const SORT_ITEM *Item, ULONG Key)
{
    ULONG i;

    if (Item->Key != Key)
        return FALSE;
    for (i = 0; i < sizeof(Item->Tag); i++)
    {
        if (Item->Tag[i] != (UCHAR)Key)
            return FALSE;
    }
    return TRUE;
}

int main(void)
{
    SORT_ITEM Items[4];
    ULONG Values[5] = {30, 10, 50, 20, 40};

    Fill(&Items[0], 0x33);
    Fill(&Items[1], 0x11);
    Fill(&Items[2], 0x22);
    Fill(&Items[3], 0x77);
    EngSort((PBYTE)Items, 3, sizeof(SORT_ITEM), CompareItems);
    HOST_CHECK(Intact(&Items[0], 0x11));
    HOST_CHECK(Intact(&Items[1], 0x22));
    HOST_CHECK(Intact(&Items[2], 0x33));
    HOST_CHECK(Intact(&Items[3], 0x77));

    EngSort((PBYTE)Values, 4, sizeof(ULONG), CompareItems);
    HOST_CHECK(Values[0] == 10 && Values[1] == 20 && Values[2] == 30 && Values[3] == 50);
    HOST_CHECK(Values[4] == 40);

    return HOST_CHECK_DONE();
}
