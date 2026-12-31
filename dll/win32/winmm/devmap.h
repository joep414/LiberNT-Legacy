/*
 * PROJECT:     LiberNT Multimedia API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Find a device in a wave device map, and move the default device to its front
 * COPYRIGHT:   Copyright 2011 Andrew Eikum for CodeWeavers
 *              Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <assert.h>

typedef const WCHAR *(*WINMM_DEVMAP_ID)(const void *entry);

static inline BOOL WINMM_DevMapSameId(const WCHAR *a, const WCHAR *b)
{
    while (*a && *a == *b)
    {
        a++;
        b++;
    }
    return *a == *b;
}

/* Returns count when no entry has the id */
static inline UINT WINMM_DevMapFind(void **map, UINT count, const WCHAR *id, WINMM_DEVMAP_ID id_of)
{
    UINT i;

    if (!id)
        return count;
    for (i = 0; i < count && !WINMM_DevMapSameId(id_of(map[i]), id); ++i)
        ;
    return i;
}

static inline BOOL WINMM_DevMapSetDefault(void **map, UINT count, const WCHAR *default_id, WINMM_DEVMAP_ID id_of)
{
    void *found;
    UINT i;

    assert(id_of != NULL);
    if (!count || !default_id)
        return FALSE;
    assert(map != NULL);

    i = WINMM_DevMapFind(map, count, default_id, id_of);
    if (i == count)
        return FALSE;

    found = map[i];
    for (; i; --i)
        map[i] = map[i - 1];
    map[0] = found;
    return TRUE;
}
