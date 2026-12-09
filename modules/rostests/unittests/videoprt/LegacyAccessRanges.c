/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     VideoPort keeps the miniport legacy ranges out of its access ranges
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>

typedef struct _VIDEO_ACCESS_RANGE
{
    LARGE_INTEGER RangeStart;
    ULONG RangeLength;
    UCHAR RangeInIoSpace;
    UCHAR RangeVisible;
    UCHAR RangeShareable;
    UCHAR RangePassive;
} VIDEO_ACCESS_RANGE;

#include <vprange.h>

typedef struct _ASSIGNED_RANGE
{
    BOOLEAN InIoSpace;
    LONGLONG Start;
    ULONG Length;
} ASSIGNED_RANGE;

/* The legacy list of the ASPEED AST graphics miniport */
static const VIDEO_ACCESS_RANGE AstLegacy[] =
{
    { { .QuadPart = 0xC0000 }, 0x10000, 0, 0, 0, 0 },
    { { .QuadPart = 0xA0000 }, 0x20000, 0, 0, 1, 0 },
    { { .QuadPart = 0x3B0 }, 0xC, 1, 1, 1, 0 },
    { { .QuadPart = 0x3C0 }, 0x20, 1, 1, 1, 0 },
};

/* Its three BARs followed by the legacy ranges VideoPort added to the requirements */
static const ASSIGNED_RANGE AstAssigned[] =
{
    { FALSE, 0xD0000000, 0x4000000 },
    { FALSE, 0xD4000000, 0x20000 },
    { TRUE, 0xE000, 0x80 },
    { FALSE, 0xC0000, 0x10000 },
    { FALSE, 0xA0000, 0x20000 },
    { TRUE, 0x3B0, 0xC },
    { TRUE, 0x3C0, 0x20 },
};

static
BOOLEAN
IsLegacy(
    _In_ BOOLEAN InIoSpace,
    _In_ LONGLONG Start,
    _In_ ULONG Length)
{
    return VpIsLegacyAccessRange(InIoSpace, Start, Length, AstLegacy, ARRAYSIZE(AstLegacy));
}

START_TEST(LegacyAccessRanges)
{
    ULONG Index, Returned = 0;

    ok_int(IsLegacy(FALSE, 0xC0000, 0x10000), TRUE);
    ok_int(IsLegacy(FALSE, 0xA0000, 0x20000), TRUE);
    ok_int(IsLegacy(TRUE, 0x3B0, 0xC), TRUE);
    ok_int(IsLegacy(TRUE, 0x3C0, 0x20), TRUE);

    /* A BAR is never a legacy range */
    ok_int(IsLegacy(FALSE, 0xD0000000, 0x4000000), FALSE);
    ok_int(IsLegacy(TRUE, 0xE000, 0x80), FALSE);

    /* The address space, the start and the length must all match */
    ok_int(IsLegacy(TRUE, 0xA0000, 0x20000), FALSE);
    ok_int(IsLegacy(FALSE, 0x3C0, 0x20), FALSE);
    ok_int(IsLegacy(FALSE, 0xA0000, 0x10000), FALSE);
    ok_int(IsLegacy(FALSE, 0xB0000, 0x20000), FALSE);

    /* A miniport without legacy ranges has none to recognize */
    ok_int(VpIsLegacyAccessRange(FALSE, 0xA0000, 0x20000, NULL, 0), FALSE);

    /* The miniport sizes its request for its three BARs, as it does on XP */
    for (Index = 0; Index < ARRAYSIZE(AstAssigned); Index++)
    {
        if (!IsLegacy(AstAssigned[Index].InIoSpace, AstAssigned[Index].Start, AstAssigned[Index].Length))
            Returned++;
    }
    ok_int(Returned, 3);
}
