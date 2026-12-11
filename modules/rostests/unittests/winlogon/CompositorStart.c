/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the winlogon desktop compositor start policy
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>
#include <dwmstart.h>

START_TEST(CompositorStart)
{
    ok_int(WlShouldStartCompositor(TRUE, FALSE, TRUE), TRUE);
    ok_int(WlShouldStartCompositor(FALSE, TRUE, TRUE), TRUE);
    ok_int(WlShouldStartCompositor(TRUE, FALSE, FALSE), FALSE);
    ok_int(WlShouldStartCompositor(FALSE, TRUE, FALSE), FALSE);
    ok_int(WlShouldStartCompositor(FALSE, FALSE, TRUE), FALSE);
}
