/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where VideoPortGetRomImage reads an adapter's ROM from
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>
#include <vprom.h>

START_TEST(RomImage)
{
    /* A PCI adapter reads its own expansion ROM first */
    ok_int(VpRomSourceAfter(VpRomNone, TRUE, TRUE), VpRomFromPci);
    ok_int(VpRomSourceAfter(VpRomNone, TRUE, FALSE), VpRomFromPci);

    /* The legacy shadow needs the CSRSS address space that maps it */
    ok_int(VpRomSourceAfter(VpRomFromPci, TRUE, TRUE), VpRomFromShadow);
    ok_int(VpRomSourceAfter(VpRomNone, FALSE, TRUE), VpRomFromShadow);

    /* During a boot start no CSRSS exists yet, so there is no shadow to read */
    ok_int(VpRomSourceAfter(VpRomFromPci, TRUE, FALSE), VpRomNone);
    ok_int(VpRomSourceAfter(VpRomNone, FALSE, FALSE), VpRomNone);

    /* Nothing follows the shadow */
    ok_int(VpRomSourceAfter(VpRomFromShadow, TRUE, TRUE), VpRomNone);
    ok_int(VpRomSourceAfter(VpRomFromShadow, FALSE, TRUE), VpRomNone);
}
