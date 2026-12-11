/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for retiring the software fallback adapters under an XDDM display
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>
#include <xddm_core.h>

START_TEST(XddmFallback)
{
    /* BasicDisplay and BasicRender are the fallbacks; a hardware miniport is not */
    ok_int(DxgkXddmIsFallback(TRUE, FALSE), TRUE);
    ok_int(DxgkXddmIsFallback(FALSE, TRUE), TRUE);
    ok_int(DxgkXddmIsFallback(FALSE, FALSE), FALSE);

    /* A fallback that starts while an XDDM display exists stays retired */
    ok_int(DxgkXddmFallbackYieldsAtStart(TRUE, TRUE), TRUE);
    ok_int(DxgkXddmFallbackYieldsAtStart(TRUE, FALSE), FALSE);
    ok_int(DxgkXddmFallbackYieldsAtStart(FALSE, TRUE), FALSE);

    /* Only the first arrival and the last departure change the fallbacks */
    ok_int(DxgkXddmPresenceChanged(0, 1), TRUE);
    ok_int(DxgkXddmPresenceChanged(1, 2), FALSE);
    ok_int(DxgkXddmPresenceChanged(2, 1), FALSE);
    ok_int(DxgkXddmPresenceChanged(1, 0), TRUE);
    ok_int(DxgkXddmPresenceChanged(0, 0), FALSE);

    /* An XDDM display retires a started fallback */
    ok_int(DxgkXddmFallbackAction(TRUE, TRUE, TRUE, FALSE), DxgkXddmFallbackRetire);
    /* A fallback that is not started has nothing to stop */
    ok_int(DxgkXddmFallbackAction(TRUE, TRUE, FALSE, TRUE), DxgkXddmFallbackKeep);
    /* The last XDDM display gone, a retired fallback starts again */
    ok_int(DxgkXddmFallbackAction(TRUE, FALSE, FALSE, TRUE), DxgkXddmFallbackRestore);
    /* A fallback stopped for another reason is not restarted */
    ok_int(DxgkXddmFallbackAction(TRUE, FALSE, FALSE, FALSE), DxgkXddmFallbackKeep);
    ok_int(DxgkXddmFallbackAction(TRUE, FALSE, TRUE, FALSE), DxgkXddmFallbackKeep);
    /* A hardware adapter is never touched */
    ok_int(DxgkXddmFallbackAction(FALSE, TRUE, TRUE, FALSE), DxgkXddmFallbackKeep);
    ok_int(DxgkXddmFallbackAction(FALSE, FALSE, FALSE, TRUE), DxgkXddmFallbackKeep);
}
