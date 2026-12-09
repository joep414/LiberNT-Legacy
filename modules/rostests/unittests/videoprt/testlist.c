/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for VideoPort
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_InterruptSelection(void);
extern void func_LegacyAccessRanges(void);

const struct test winetest_testlist[] =
{
    { "InterruptSelection", func_InterruptSelection },
    { "LegacyAccessRanges", func_LegacyAccessRanges },
    { 0, 0 }
};
