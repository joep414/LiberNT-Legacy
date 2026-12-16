/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the outputs of a wined3d adapter on an XDDM display
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>
#include <reactos_xddm.h>

START_TEST(XddmOutputs)
{
    ok_int(wined3d_adapter_may_lack_kmt(TRUE), TRUE);
    ok_int(wined3d_adapter_may_lack_kmt(FALSE), FALSE);

    ok_int(wined3d_output_usable(TRUE, TRUE), TRUE);
    ok_int(wined3d_output_usable(TRUE, FALSE), FALSE);
    ok_int(wined3d_output_usable(FALSE, FALSE), TRUE);
    ok_int(wined3d_output_usable(FALSE, TRUE), FALSE);

    ok_int(wined3d_adapter_needs_no3d_fallback(FALSE, 0), TRUE);
    ok_int(wined3d_adapter_needs_no3d_fallback(FALSE, 1), FALSE);
    ok_int(wined3d_adapter_needs_no3d_fallback(TRUE, 0), FALSE);
    ok_int(wined3d_adapter_needs_no3d_fallback(TRUE, 1), FALSE);

    ok_int(wined3d_no3d_renders(TRUE, TRUE), TRUE);
    ok_int(wined3d_no3d_renders(TRUE, FALSE), TRUE);
    ok_int(wined3d_no3d_renders(FALSE, TRUE), FALSE);
    ok_int(wined3d_no3d_renders(FALSE, FALSE), TRUE);

    ok_int(wined3d_no3d_uses_primary_luid(TRUE, TRUE), TRUE);
    ok_int(wined3d_no3d_uses_primary_luid(TRUE, FALSE), FALSE);
    ok_int(wined3d_no3d_uses_primary_luid(FALSE, TRUE), FALSE);
    ok_int(wined3d_no3d_uses_primary_luid(FALSE, FALSE), FALSE);
}
