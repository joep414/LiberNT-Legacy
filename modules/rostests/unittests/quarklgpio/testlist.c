/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for the Intel Quark legacy GPIO driver
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_CompatInterface(void);
extern void func_LegacyGpioPins(void);

const struct test winetest_testlist[] =
{
    { "CompatInterface", func_CompatInterface },
    { "LegacyGpioPins", func_LegacyGpioPins },
    { 0, 0 }
};
