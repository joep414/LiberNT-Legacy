/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Pentium LOCK errata workaround applies to Pentium models only
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>
#include <p5errata.h>

#define CPU_STEP(Model, Stepping) (((Model) << 8) | (Stepping))

START_TEST(PentiumLockErrata)
{
    ULONG Model;

    for (Model = 0; Model < 9; Model++)
    {
        ok(KiIsPentiumLockErrataPresent(5, CPU_STEP(Model, 0)),
           "Family 5 model %lu has the errata\n", Model);
        ok(KiIsPentiumLockErrataPresent(5, CPU_STEP(Model, 0xF)),
           "Family 5 model %lu stepping 15 has the errata\n", Model);
    }

    /* Quark X1000 */
    ok_int(KiIsPentiumLockErrataPresent(5, CPU_STEP(9, 0)), FALSE);
    ok_int(KiIsPentiumLockErrataPresent(5, CPU_STEP(9, 0xF)), FALSE);
    ok_int(KiIsPentiumLockErrataPresent(5, CPU_STEP(0xF, 0)), FALSE);

    ok_int(KiIsPentiumLockErrataPresent(4, CPU_STEP(8, 0)), FALSE);
    ok_int(KiIsPentiumLockErrataPresent(6, CPU_STEP(1, 9)), FALSE);
    ok_int(KiIsPentiumLockErrataPresent(15, CPU_STEP(2, 7)), FALSE);
}
