/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for PnP resource assignment
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_ClaimBlocks(void);
extern void func_LegacyRanges(void);

const struct test winetest_testlist[] =
{
    { "ClaimBlocks", func_ClaimBlocks },
    { "LegacyRanges", func_LegacyRanges },
    { 0, 0 }
};
