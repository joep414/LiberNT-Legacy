/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for the addresses the kernel debugger publishes
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_ServiceResume(void);
extern void func_WireAddresses(void);

const struct test winetest_testlist[] =
{
    { "ServiceResume", func_ServiceResume },
    { "WireAddresses", func_WireAddresses },
    { 0, 0 }
};
