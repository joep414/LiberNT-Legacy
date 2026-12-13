/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for the DMap direct memory mapper
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_DmapNames(void);

const struct test winetest_testlist[] =
{
    { "DmapNames", func_DmapNames },
    { 0, 0 }
};
