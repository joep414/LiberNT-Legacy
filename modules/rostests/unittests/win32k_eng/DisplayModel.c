/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the win32k display driver model policy
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>
#include <devmodel.h>

static
ULONG
PickPrimary(
    _In_reads_(Count) const BOOLEAN *HasVga,
    _In_reads_(Count) const BOOLEAN *Wddm,
    _In_reads_(Count) const BOOLEAN *Attached,
    _In_ ULONG Count)
{
    ULONG Index, Best = 0, BestRank = 0, Rank;

    for (Index = 0; Index < Count; Index++)
    {
        Rank = EngpPrimaryRank(HasVga[Index], Wddm[Index], Attached[Index]);
        if (Rank > BestRank)
        {
            BestRank = Rank;
            Best = Index;
        }
    }
    return Best;
}

START_TEST(DisplayModel)
{
    ok_int(EngpOpensThroughWddmHandOver(FALSE, FALSE), FALSE);
    ok_int(EngpOpensThroughWddmHandOver(FALSE, TRUE), FALSE);
    ok_int(EngpOpensThroughWddmHandOver(TRUE, FALSE), FALSE);
    ok_int(EngpOpensThroughWddmHandOver(TRUE, TRUE), TRUE);

    ok_int(EngpPrimaryRank(TRUE, FALSE, TRUE), 0);
    ok_int(EngpPrimaryRank(TRUE, TRUE, TRUE), 0);
    ok_int(EngpPrimaryRank(FALSE, FALSE, FALSE) > EngpPrimaryRank(FALSE, TRUE, TRUE), TRUE);
    ok_int(EngpPrimaryRank(FALSE, FALSE, TRUE) > EngpPrimaryRank(FALSE, FALSE, FALSE), TRUE);
    ok_int(EngpPrimaryRank(FALSE, TRUE, TRUE) > EngpPrimaryRank(FALSE, TRUE, FALSE), TRUE);
    ok_int(EngpPrimaryRank(FALSE, TRUE, FALSE) > 0, TRUE);

    ok_int(EngpCountsAsXddmDisplay(TRUE, FALSE, FALSE, FALSE), TRUE);
    ok_int(EngpCountsAsXddmDisplay(FALSE, FALSE, FALSE, FALSE), FALSE);
    ok_int(EngpCountsAsXddmDisplay(TRUE, TRUE, FALSE, FALSE), FALSE);
    ok_int(EngpCountsAsXddmDisplay(TRUE, FALSE, TRUE, FALSE), FALSE);
    ok_int(EngpCountsAsXddmDisplay(TRUE, FALSE, FALSE, TRUE), FALSE);

    ok_int(EngpMayAttachToDesktop(FALSE, TRUE, TRUE, TRUE), FALSE);
    ok_int(EngpMayAttachToDesktop(TRUE, TRUE, TRUE, FALSE), TRUE);
    ok_int(EngpMayAttachToDesktop(FALSE, TRUE, FALSE, TRUE), TRUE);
    ok_int(EngpMayAttachToDesktop(FALSE, TRUE, FALSE, FALSE), FALSE);
    ok_int(EngpMayAttachToDesktop(FALSE, FALSE, TRUE, TRUE), TRUE);
    ok_int(EngpMayAttachToDesktop(FALSE, FALSE, TRUE, FALSE), FALSE);

    ok_int(EngpKeepsGraphicsDevice(FALSE, TRUE, TRUE), FALSE);
    ok_int(EngpKeepsGraphicsDevice(TRUE, TRUE, TRUE), TRUE);
    ok_int(EngpKeepsGraphicsDevice(FALSE, TRUE, FALSE), TRUE);
    ok_int(EngpKeepsGraphicsDevice(FALSE, FALSE, TRUE), TRUE);

    ok_int(EngpCompositionSupported(TRUE, TRUE, TRUE), TRUE);
    ok_int(EngpCompositionSupported(TRUE, TRUE, FALSE), FALSE);
    ok_int(EngpCompositionSupported(TRUE, FALSE, FALSE), TRUE);
    ok_int(EngpCompositionSupported(FALSE, FALSE, FALSE), TRUE);

    {
        const BOOLEAN HasVga[] = { FALSE, FALSE, TRUE };
        const BOOLEAN Wddm[] = { TRUE, FALSE, FALSE };
        const BOOLEAN Attached[] = { TRUE, FALSE, TRUE };
        ok_int(PickPrimary(HasVga, Wddm, Attached, 3), 1);
    }
    {
        const BOOLEAN HasVga[] = { FALSE, FALSE };
        const BOOLEAN Wddm[] = { TRUE, TRUE };
        const BOOLEAN Attached[] = { FALSE, TRUE };
        ok_int(PickPrimary(HasVga, Wddm, Attached, 2), 1);
    }
    {
        const BOOLEAN HasVga[] = { FALSE, FALSE };
        const BOOLEAN Wddm[] = { FALSE, FALSE };
        const BOOLEAN Attached[] = { FALSE, FALSE };
        ok_int(PickPrimary(HasVga, Wddm, Attached, 2), 0);
    }
}
