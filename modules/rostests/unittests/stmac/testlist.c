/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for the Intel Quark X1000 Ethernet driver
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_StmacHardware(void);

const struct test winetest_testlist[] =
{
    { "StmacHardware", func_StmacHardware },
    { 0, 0 }
};
