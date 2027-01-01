/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A driver buffer receives only what changed and waits only when the card may still read it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/wined3d/xddm_shadow.c"
#include <hostcheck.h>

#define SIZE 4096

static struct
{
    struct xddm_buffer buffer;
    unsigned int buffers, locks;
    DWORD flags;
    BOOL locked, indices;
    HRESULT result;
    BYTE memory[SIZE];
} Card;

static BYTE Data[SIZE];

HRESULT xddm_buffer_create(struct xddm_device *device, BOOL indices, DWORD hints, DWORD size, struct xddm_buffer **buffer)
{
    HOST_CHECK(hints == DDSCAPS2_NPATCHES);
    *buffer = NULL;
    if (FAILED(Card.result))
        return Card.result;
    HOST_CHECK(!Card.buffers);
    Card.buffers++;
    Card.indices = indices;
    Card.buffer.size = size;
    *buffer = &Card.buffer;
    return DD_OK;
}

void xddm_buffer_destroy(struct xddm_buffer *buffer)
{
    HOST_CHECK(buffer == &Card.buffer && Card.buffers == 1);
    Card.buffers--;
}

HRESULT xddm_buffer_lock(struct xddm_buffer *buffer, DWORD flags, void **memory)
{
    HOST_CHECK(!Card.locked);
    *memory = NULL;
    if (FAILED(Card.result))
        return Card.result;
    Card.locks++;
    Card.flags = flags;
    Card.locked = TRUE;
    if (flags & DDLOCK_DISCARDCONTENTS)
        memset(Card.memory, 0xdd, sizeof(Card.memory));
    *memory = Card.memory;
    return DD_OK;
}

void xddm_buffer_unlock(struct xddm_buffer *buffer)
{
    HOST_CHECK(Card.locked);
    Card.locked = FALSE;
}

static struct xddm_shadow *make(BOOL indices)
{
    struct xddm_shadow *shadow;
    unsigned int i;

    memset(&Card, 0, sizeof(Card));
    memset(Card.memory, 0xcc, sizeof(Card.memory));
    for (i = 0; i < SIZE; ++i)
        Data[i] = i % 199;
    HOST_CHECK(xddm_shadow_create(NULL, indices, DDSCAPS2_NPATCHES, SIZE, &shadow) == DD_OK && Card.buffers == 1 && Card.indices == indices);
    return shadow;
}

static unsigned int copied(void)
{
    unsigned int i, count = 0;

    for (i = 0; i < SIZE; ++i)
        count += Card.memory[i] == Data[i];
    return count;
}

static void test_ranges(void)
{
    struct xddm_shadow *shadow = make(FALSE);

    HOST_CHECK(xddm_shadow_dirty(shadow, 0, 1) && xddm_shadow_dirty(shadow, SIZE - 1, SIZE) && !xddm_shadow_replaces(shadow));
    HOST_CHECK(xddm_shadow_load(shadow, Data, 100, 200) == DD_OK && Card.locks == 1 && Card.flags == DDLOCK_NOOVERWRITE);
    HOST_CHECK(!Card.locked && copied() == 100 && !memcmp(Card.memory + 100, Data + 100, 100));
    HOST_CHECK(!xddm_shadow_dirty(shadow, 100, 200) && xddm_shadow_dirty(shadow, 99, 100) && xddm_shadow_dirty(shadow, 200, 201));
    HOST_CHECK(xddm_shadow_dirty(shadow, 0, SIZE) && xddm_shadow_dirty(shadow, 150, 201) && !xddm_shadow_dirty(shadow, 120, 130));
    HOST_CHECK(xddm_shadow_load(shadow, Data, 120, 130) == DD_OK && Card.locks == 1);
    HOST_CHECK(xddm_shadow_load(shadow, Data, 50, 250) == DD_OK && Card.locks == 2 && copied() == 200);
    HOST_CHECK(Card.flags == DDLOCK_NOOVERWRITE);
    HOST_CHECK(xddm_shadow_load(shadow, Data, 0, SIZE) == DD_OK && copied() == SIZE && !xddm_shadow_dirty(shadow, 0, SIZE));
    HOST_CHECK(Card.locks == 3 && xddm_shadow_load(shadow, Data, 0, SIZE) == DD_OK && Card.locks == 3);

    memset(Data, 1, SIZE);
    xddm_shadow_change(shadow, 10, 20, TRUE);
    HOST_CHECK(!xddm_shadow_replaces(shadow) && xddm_shadow_dirty(shadow, 0, 11) && xddm_shadow_dirty(shadow, 29, 40));
    HOST_CHECK(!xddm_shadow_dirty(shadow, 0, 10) && !xddm_shadow_dirty(shadow, 30, 40));
    HOST_CHECK(xddm_shadow_load(shadow, Data, 0, SIZE) == DD_OK && Card.flags == DDLOCK_NOOVERWRITE);
    HOST_CHECK(Card.memory[9] == 9 && Card.memory[10] == 1 && Card.memory[29] == 1 && Card.memory[30] == 30);

    xddm_shadow_change(shadow, 100, 20, FALSE);
    xddm_shadow_change(shadow, 300, 20, TRUE);
    HOST_CHECK(xddm_shadow_replaces(shadow));
    HOST_CHECK(xddm_shadow_load(shadow, Data, 300, 320) == DD_OK && !Card.flags && xddm_shadow_replaces(shadow));
    HOST_CHECK(xddm_shadow_load(shadow, Data, 100, 120) == DD_OK && !Card.flags && !xddm_shadow_replaces(shadow));
    xddm_shadow_change(shadow, 400, 20, TRUE);
    HOST_CHECK(xddm_shadow_load(shadow, Data, 0, SIZE) == DD_OK && Card.flags == DDLOCK_NOOVERWRITE);

    xddm_shadow_change(shadow, 4000, 1000, TRUE);
    HOST_CHECK(xddm_shadow_dirty(shadow, SIZE - 1, SIZE) && !xddm_shadow_dirty(shadow, 0, 4000));
    HOST_CHECK(xddm_shadow_load(shadow, Data, 0, SIZE) == DD_OK);
    xddm_shadow_change(shadow, SIZE, 10, TRUE);
    HOST_CHECK(!xddm_shadow_dirty(shadow, 0, SIZE));
    xddm_shadow_destroy(shadow);
    HOST_CHECK(!Card.buffers);
}

static void test_merging(void)
{
    struct xddm_shadow *shadow = make(FALSE);

    xddm_shadow_change(shadow, 5, 5, FALSE);
    HOST_CHECK(!xddm_shadow_replaces(shadow));
    HOST_CHECK(xddm_shadow_load(shadow, Data, 100, 200) == DD_OK && Card.flags == DDLOCK_NOOVERWRITE);
    HOST_CHECK(!xddm_shadow_replaces(shadow));
    HOST_CHECK(xddm_shadow_load(shadow, Data, 0, SIZE) == DD_OK && !shadow->range_count);
    xddm_shadow_change(shadow, 16, 8, TRUE);
    xddm_shadow_change(shadow, 8, 8, TRUE);
    HOST_CHECK(shadow->range_count == 1 && shadow->ranges[0].start == 8 && shadow->ranges[0].end == 24);
    xddm_shadow_change(shadow, 4, 8, TRUE);
    HOST_CHECK(shadow->range_count == 1 && shadow->ranges[0].start == 4 && shadow->ranges[0].end == 24);
    xddm_shadow_change(shadow, 40, 8, TRUE);
    xddm_shadow_change(shadow, 20, 30, TRUE);
    HOST_CHECK(shadow->range_count == 1 && shadow->ranges[0].start == 4 && shadow->ranges[0].end == 50);
    xddm_shadow_change(shadow, SIZE - 8, 100, TRUE);
    xddm_shadow_change(shadow, SIZE + 8, 100, TRUE);
    HOST_CHECK(shadow->range_count == 2 && shadow->ranges[1].start == SIZE - 8 && shadow->ranges[1].end == SIZE);
    HOST_CHECK(xddm_shadow_load(shadow, Data, 0, SIZE) == DD_OK && !xddm_shadow_replaces(shadow));
    xddm_shadow_change(shadow, 0, 0, TRUE);
    HOST_CHECK(xddm_shadow_replaces(shadow));
    xddm_shadow_destroy(shadow);
}

static void test_replacing(void)
{
    struct xddm_shadow *shadow = make(FALSE);

    HOST_CHECK(xddm_shadow_load(shadow, Data, 0, SIZE) == DD_OK);
    xddm_shadow_change(shadow, 8, 8, FALSE);
    xddm_shadow_change(shadow, 0, 0, TRUE);
    HOST_CHECK(xddm_shadow_replaces(shadow) && shadow->range_count == 1);
    HOST_CHECK(xddm_shadow_load(shadow, Data, 64, 128) == DD_OK && Card.flags == DDLOCK_DISCARDCONTENTS && copied() < 100);
    HOST_CHECK(!xddm_shadow_replaces(shadow) && xddm_shadow_dirty(shadow, 0, 64) && xddm_shadow_dirty(shadow, 128, SIZE));
    HOST_CHECK(xddm_shadow_load(shadow, Data, 0, 64) == DD_OK && Card.flags == DDLOCK_NOOVERWRITE);
    HOST_CHECK(!memcmp(Card.memory, Data, 128));
    HOST_CHECK(xddm_shadow_load(shadow, Data, 0, SIZE) == DD_OK && copied() == SIZE);

    xddm_shadow_change(shadow, 0, SIZE, FALSE);
    HOST_CHECK(xddm_shadow_replaces(shadow));
    Card.result = DDERR_SURFACELOST;
    HOST_CHECK(xddm_shadow_load(shadow, Data, 0, SIZE) == DDERR_SURFACELOST && xddm_shadow_dirty(shadow, 0, 1));
    HOST_CHECK(xddm_shadow_replaces(shadow));
    Card.result = DD_OK;
    HOST_CHECK(xddm_shadow_load(shadow, Data, 0, SIZE) == DD_OK && Card.flags == DDLOCK_DISCARDCONTENTS && copied() == SIZE);
    xddm_shadow_destroy(shadow);

    Card.result = DDERR_OUTOFMEMORY;
    HOST_CHECK(xddm_shadow_create(NULL, FALSE, DDSCAPS2_NPATCHES, SIZE, &shadow) == DDERR_OUTOFMEMORY && !shadow);
}

static void test_many_ranges(void)
{
    struct xddm_shadow *shadow = make(FALSE);
    unsigned int i;

    HOST_CHECK(xddm_shadow_load(shadow, Data, 0, SIZE) == DD_OK);
    for (i = 0; i < 100; ++i)
        xddm_shadow_change(shadow, i * 8, 8, TRUE);
    HOST_CHECK(shadow->range_count == 1 && shadow->ranges[0].start == 0 && shadow->ranges[0].end == 800);
    HOST_CHECK(xddm_shadow_load(shadow, Data, 0, SIZE) == DD_OK);
    memset(Data, 7, SIZE);
    for (i = 0; i < 100; ++i)
        xddm_shadow_change(shadow, i * 32, 8, TRUE);
    HOST_CHECK(shadow->range_count <= XDDM_DIRTY_RANGES);
    for (i = 0; i < 100; ++i)
        HOST_CHECK(xddm_shadow_dirty(shadow, i * 32, i * 32 + 8));
    HOST_CHECK(xddm_shadow_load(shadow, Data, 0, SIZE) == DD_OK);
    for (i = 0; i < 100; ++i)
        HOST_CHECK(Card.memory[i * 32] == 7 && Card.memory[i * 32 + 7] == 7);

    memset(Data, 9, SIZE);
    xddm_shadow_change(shadow, 0, 0, FALSE);
    for (i = 0; i < 100; ++i)
        HOST_CHECK(xddm_shadow_load(shadow, Data, i * 32 + 8, i * 32 + 16) == DD_OK && !xddm_shadow_dirty(shadow, i * 32 + 8, i * 32 + 16));
    for (i = 0; i < SIZE; ++i)
        HOST_CHECK(xddm_shadow_dirty(shadow, i, i + 1) || Card.memory[i] == 9);
    xddm_shadow_destroy(shadow);
}

static void test_scans(void)
{
    static const WORD words[] = {7, 3, 0xffff, 9, 4, 5};
    static const DWORD dwords[] = {70000, 5, 90000};
    struct xddm_shadow *shadow = make(TRUE);
    DWORD low, high;
    WORD *data = (WORD *)Data;

    xddm_scan_indices(words, 2, 6, &low, &high);
    HOST_CHECK(low == 3 && high == 0xffff);
    xddm_scan_indices(words + 3, 2, 3, &low, &high);
    HOST_CHECK(low == 4 && high == 9);
    xddm_scan_indices(dwords, 4, 3, &low, &high);
    HOST_CHECK(low == 5 && high == 90000);

    memcpy(data, words, sizeof(words));
    xddm_shadow_scan(shadow, Data, 2, 3, 3, &low, &high);
    HOST_CHECK(low == 4 && high == 9);
    data[4] = 1;
    xddm_shadow_scan(shadow, Data, 2, 3, 3, &low, &high);
    HOST_CHECK(low == 4 && high == 9);
    xddm_shadow_scan(shadow, Data, 2, 3, 2, &low, &high);
    HOST_CHECK(low == 1 && high == 9);
    xddm_shadow_change(shadow, 0, 2, TRUE);
    xddm_shadow_scan(shadow, Data, 2, 3, 3, &low, &high);
    HOST_CHECK(low == 1 && high == 9);
    data[2] = 2;
    xddm_shadow_scan(shadow, Data, 2, 2, 1, &low, &high);
    HOST_CHECK(low == 2 && high == 2);
    xddm_shadow_scan(shadow, Data, 2, 1, 2, &low, &high);
    HOST_CHECK(low == 2 && high == 3);
    xddm_shadow_scan(shadow, Data, 2, 65, 1, &low, &high);
    xddm_shadow_scan(shadow, Data, 2, 0, 1, &low, &high);
    HOST_CHECK(low == 7 && high == 7);
    xddm_shadow_scan(shadow, Data, 2, 0, 65, &low, &high);
    HOST_CHECK(low < 7 && high > 7);
    memcpy(Data, dwords, sizeof(dwords));
    xddm_shadow_change(shadow, 0, 0, TRUE);
    xddm_shadow_scan(shadow, Data, 2, 0, 1, &low, &high);
    HOST_CHECK(low == 70000 % 65536);
    xddm_shadow_scan(shadow, Data, 4, 0, 1, &low, &high);
    HOST_CHECK(low == 70000 && high == 70000);
    xddm_shadow_destroy(shadow);
}

static BOOL wants(struct xddm_shadow *shadow, BOOL dynamic, DWORD count)
{
    return xddm_shadow_worthwhile(shadow, dynamic, 100, 200, count);
}

static void test_policy(void)
{
    struct xddm_shadow *shadow = make(FALSE);
    unsigned int i;

    for (i = 0; i < 20; ++i)
        xddm_shadow_change(shadow, i, 1, FALSE);
    HOST_CHECK(xddm_shadow_settled(shadow, FALSE) && !xddm_shadow_settled(shadow, TRUE));
    HOST_CHECK(wants(shadow, FALSE, 3) && wants(shadow, TRUE, 64) && !wants(shadow, TRUE, 63));
    xddm_shadow_destroy(shadow);

    shadow = make(FALSE);
    for (i = 0; i < XDDM_REPEATED_DRAWS; ++i)
        HOST_CHECK(!wants(shadow, TRUE, 3));
    HOST_CHECK(wants(shadow, TRUE, 3) && wants(shadow, TRUE, 3));
    HOST_CHECK(xddm_shadow_load(shadow, Data, 0, SIZE) == DD_OK);
    xddm_shadow_change(shadow, 100, 100, TRUE);
    HOST_CHECK(!wants(shadow, TRUE, 3) && wants(shadow, TRUE, 64));
    HOST_CHECK(xddm_shadow_worthwhile(shadow, TRUE, 0, 100, 3) && xddm_shadow_settled(shadow, FALSE));

    xddm_shadow_change(shadow, 100, 100, FALSE);
    for (i = 0; i < XDDM_REPEATED_DRAWS; ++i)
        HOST_CHECK(!wants(shadow, TRUE, 1000));
    HOST_CHECK(wants(shadow, TRUE, 1000));
    xddm_shadow_change(shadow, 0, 0, FALSE);
    HOST_CHECK(wants(shadow, TRUE, 64) && !wants(shadow, TRUE, 63) && wants(shadow, FALSE, 3));
    xddm_shadow_change(shadow, 100, 100, FALSE);
    HOST_CHECK(wants(shadow, FALSE, 3) && xddm_shadow_settled(shadow, FALSE));
    HOST_CHECK(xddm_shadow_load(shadow, Data, 0, SIZE) == DD_OK);
    xddm_shadow_change(shadow, 100, 100, FALSE);
    HOST_CHECK(!xddm_shadow_settled(shadow, FALSE) && !wants(shadow, FALSE, 1000));
    HOST_CHECK(xddm_shadow_worthwhile(shadow, FALSE, 0, 100, 3));
    xddm_shadow_destroy(shadow);
}

int main(void)
{
    test_ranges();
    test_merging();
    test_replacing();
    test_many_ranges();
    test_scans();
    test_policy();
    return HOST_CHECK_DONE();
}
