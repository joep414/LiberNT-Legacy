/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for the HAL local APIC
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_IcrBusy(void);

const struct test winetest_testlist[] =
{
    { "IcrBusy", func_IcrBusy },
    { 0, 0 }
};
