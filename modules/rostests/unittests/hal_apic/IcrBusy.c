/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A sender waits for the ICR only while its delivery status can be trusted
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>
#include <apicicr.h>

#define SELF_DISPATCH_PENDING 0x00041041UL
#define SELF_DISPATCH_SENT    0x00040041UL
#define BROADCAST_PENDING     0x00085041UL
#define BROADCAST_SENT        0x00084041UL

static
VOID
TestDeliveryStatusTrusted(VOID)
{
    ok_int(HalpApicIcrBusy(SELF_DISPATCH_PENDING, FALSE), TRUE);
    ok_int(HalpApicIcrBusy(BROADCAST_PENDING, FALSE), TRUE);
    ok_int(HalpApicIcrBusy(SELF_DISPATCH_SENT, FALSE), FALSE);
    ok_int(HalpApicIcrBusy(BROADCAST_SENT, FALSE), FALSE);
}

static
VOID
TestSelfIpiStaysPending(VOID)
{
    ok_int(HalpApicIcrBusy(SELF_DISPATCH_PENDING, TRUE), FALSE);
    ok_int(HalpApicIcrBusy(BROADCAST_PENDING, TRUE), FALSE);
    ok_int(HalpApicIcrBusy(SELF_DISPATCH_SENT, TRUE), FALSE);
    ok_int(HalpApicIcrBusy(BROADCAST_SENT, TRUE), FALSE);
}

START_TEST(IcrBusy)
{
    TestDeliveryStatusTrusted();
    TestSelfIpiStaysPending();
}
