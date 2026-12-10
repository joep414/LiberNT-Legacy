/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for the boot menu startup settings
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_StartupProfiles(void);

const struct test winetest_testlist[] =
{
    { "StartupProfiles", func_StartupProfiles },
    { 0, 0 }
};
