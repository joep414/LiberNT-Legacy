/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     i386 debugger freeze ownership and target set
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <ndk/ntndk.h>

#ifndef IPI_FROZEN_STATE_RUNNING
#define IPI_FROZEN_STATE_RUNNING 0
#define IPI_FROZEN_STATE_OWNER 4
#define IPI_FROZEN_FLAG_ACTIVE 0x20
#endif

static ULONG Failures;

#ifndef ASSERT
#define ASSERT(Expression) ((Expression) ? (void)0 : (void)(Failures++, ok(FALSE, "ASSERT(%s)\n", #Expression)))
#endif

#include <freezeowner.h>

#define OWNER_ACTIVE (IPI_FROZEN_STATE_OWNER | IPI_FROZEN_FLAG_ACTIVE)

static
VOID
TestOwnership(VOID)
{
    ULONG Prcb[4];
    volatile ULONG IpiFrozen = IPI_FROZEN_STATE_RUNNING;
    PVOID volatile Owner = NULL;

    ok(KiTryAcquireFreezeOwner(Prcb, &IpiFrozen, &Owner), "First freeze failed\n");
    ok(Owner == Prcb, "Owner %p, expected %p\n", Owner, Prcb);
    ok_hex(IpiFrozen, OWNER_ACTIVE);

    ok(KiTryAcquireFreezeOwner(Prcb, &IpiFrozen, &Owner), "Nested freeze failed\n");
    ok(Owner == Prcb, "Nested freeze changed the owner to %p\n", Owner);
    ok_hex(IpiFrozen, OWNER_ACTIVE);

    ok_int(KiSwitchFreezeOwner(Prcb, &IpiFrozen, Owner, 0, 0), ContinueProcessorReselected);
    ok(Owner == Prcb, "Switch changed the owner to %p\n", Owner);
    ok_hex(IpiFrozen, OWNER_ACTIVE);

    KiReleaseFreezeOwner(Prcb, &IpiFrozen, &Owner);
    ok(Owner == NULL, "Owner %p after the thaw\n", Owner);
    ok_hex(IpiFrozen, IPI_FROZEN_STATE_RUNNING);

    ok(KiTryAcquireFreezeOwner(Prcb, &IpiFrozen, &Owner), "Second freeze failed\n");
    ok(Owner == Prcb, "Second freeze owner %p\n", Owner);
    ok_hex(IpiFrozen, OWNER_ACTIVE);
    KiReleaseFreezeOwner(Prcb, &IpiFrozen, &Owner);
    ok(Owner == NULL, "Owner %p after the second thaw\n", Owner);
    ok_hex(IpiFrozen, IPI_FROZEN_STATE_RUNNING);
}

static
VOID
TestContendedOwnership(VOID)
{
    ULONG Prcb0[4], Prcb1[4];
    volatile ULONG IpiFrozen0 = IPI_FROZEN_STATE_RUNNING;
    volatile ULONG IpiFrozen1 = IPI_FROZEN_STATE_RUNNING;
    PVOID volatile Owner = NULL;

    ok(KiTryAcquireFreezeOwner(Prcb0, &IpiFrozen0, &Owner), "Owner freeze failed\n");
    ok(!KiTryAcquireFreezeOwner(Prcb1, &IpiFrozen1, &Owner), "A second processor took a held freeze\n");
    ok(Owner == Prcb0, "Owner %p, expected %p\n", Owner, Prcb0);
    ok_hex(IpiFrozen1, IPI_FROZEN_STATE_RUNNING);

    KiReleaseFreezeOwner(Prcb0, &IpiFrozen0, &Owner);
    ok(KiTryAcquireFreezeOwner(Prcb1, &IpiFrozen1, &Owner), "Freeze not taken after the thaw\n");
    ok(Owner == Prcb1, "Owner %p, expected %p\n", Owner, Prcb1);
    ok_hex(IpiFrozen1, OWNER_ACTIVE);
    ok_hex(IpiFrozen0, IPI_FROZEN_STATE_RUNNING);
    KiReleaseFreezeOwner(Prcb1, &IpiFrozen1, &Owner);
}

static
VOID
TestTargets(VOID)
{
    ok_hex(KiFreezeTargets(0x1, 0x1), 0);
    ok_hex(KiFreezeTargets(0x2, 0x2), 0);
    ok_hex(KiFreezeTargets(0xF, 0x1), 0xE);
    ok_hex(KiFreezeTargets(0x5, 0x4), 0x1);
}

START_TEST(FreezeOwner)
{
    TestOwnership();
    TestContendedOwnership();
    TestTargets();
    ok_int(Failures, 0);
}
