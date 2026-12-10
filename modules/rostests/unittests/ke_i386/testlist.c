/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for the i386 kernel processor code
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_PentiumLockErrata(void);
extern void func_FreezeOwner(void);

const struct test winetest_testlist[] =
{
    { "PentiumLockErrata", func_PentiumLockErrata },
    { "FreezeOwner", func_FreezeOwner },
    { 0, 0 }
};
