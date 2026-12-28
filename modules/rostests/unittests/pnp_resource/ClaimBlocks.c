/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which claims refuse a firmware setting or a fixed legacy range
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>

#define CmResourceTypePort        1
#define CmResourceTypeMemory      3

#include <pnplegacy.h>

START_TEST(ClaimBlocks)
{
    /* An ordinary request is refused by every overlapping claim */
    ok_int(IopResDbClaimBlocks(IopCandidateOrdinary, IopClaimAssigned), TRUE);
    ok_int(IopResDbClaimBlocks(IopCandidateOrdinary, IopClaimBootSetting), TRUE);
    ok_int(IopResDbClaimBlocks(IopCandidateOrdinary, IopClaimHalReport), TRUE);

    /* A firmware setting is refused by what another device was given or describes in its own firmware */
    ok_int(IopResDbClaimBlocks(IopCandidateBootSetting, IopClaimAssigned), TRUE);
    ok_int(IopResDbClaimBlocks(IopCandidateBootSetting, IopClaimBootSetting), TRUE);
    ok_int(IopResDbClaimBlocks(IopCandidateBootSetting, IopClaimHalReport), FALSE);

    /* A shared bus window and a setting with a single placement may overlap another firmware setting */
    ok_int(IopResDbClaimBlocks(IopCandidateOverlappingBootSetting, IopClaimAssigned), TRUE);
    ok_int(IopResDbClaimBlocks(IopCandidateOverlappingBootSetting, IopClaimBootSetting), FALSE);
    ok_int(IopResDbClaimBlocks(IopCandidateOverlappingBootSetting, IopClaimHalReport), FALSE);

    /* A fixed legacy range shares what motherboard resources reserve through firmware */
    ok_int(IopResDbClaimBlocks(IopCandidateFixedLegacy, IopClaimAssigned), TRUE);
    ok_int(IopResDbClaimBlocks(IopCandidateFixedLegacy, IopClaimBootSetting), FALSE);
    ok_int(IopResDbClaimBlocks(IopCandidateFixedLegacy, IopClaimHalReport), TRUE);
}
