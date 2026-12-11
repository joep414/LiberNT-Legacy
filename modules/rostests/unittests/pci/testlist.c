/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for the PCI bus driver
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_BootDisplay(void);
extern void func_BridgeVga(void);

const struct test winetest_testlist[] =
{
    { "BootDisplay", func_BootDisplay },
    { "BridgeVga", func_BridgeVga },
    { 0, 0 }
};
