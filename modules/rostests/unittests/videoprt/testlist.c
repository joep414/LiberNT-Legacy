/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for VideoPort
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_AccessRangeTypes(void);
extern void func_AdapterState(void);
extern void func_FdoPnp(void);
extern void func_InterruptSelection(void);
extern void func_LegacyAccessRanges(void);
extern void func_RomImage(void);

const struct test winetest_testlist[] =
{
    { "AccessRangeTypes", func_AccessRangeTypes },
    { "AdapterState", func_AdapterState },
    { "FdoPnp", func_FdoPnp },
    { "InterruptSelection", func_InterruptSelection },
    { "LegacyAccessRanges", func_LegacyAccessRanges },
    { "RomImage", func_RomImage },
    { 0, 0 }
};
