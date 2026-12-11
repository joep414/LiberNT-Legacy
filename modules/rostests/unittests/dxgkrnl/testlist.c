/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for the DirectX graphics kernel
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_XddmFallback(void);

const struct test winetest_testlist[] =
{
    { "XddmFallback", func_XddmFallback },
    { 0, 0 }
};
