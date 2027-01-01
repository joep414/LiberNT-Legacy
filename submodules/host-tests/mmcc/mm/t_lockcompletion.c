/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     An I/O completion must not run in a thread that holds an address space lock: it stores its result in
 *              user memory, and the page fault of that store needs the same lock
 */

#include "ntos/mm/env/km/mikm.h"
#include <hostrt.h>

static MI_RWLOCK Lock;
static LIST_ENTRY Completion;
static ULONG Completions, Blocked;

/* What the APC interrupt does: it runs a special kernel APC unless the thread is in a guarded region or at APC_LEVEL */
static VOID DeliverCompletion(VOID)
{
    PKTHREAD Thread = KeGetCurrentThread();

    if (Thread->SpecialApcDisable != 0 || KeGetCurrentIrql() >= APC_LEVEL || IsListEmpty(&Thread->ApcState.ApcListHead[KernelMode]))
        return;

    RemoveEntryList(&Completion);
    Completions++;

    /* The store faults, and the fault waits for the lock when it is not free */
    if (Lock.Readers.Ptr != NULL)
        Blocked++;
}

VOID NTAPI KiCheckForKernelApcDelivery(VOID)
{
    DeliverCompletion();
}

static VOID QueueCompletion(VOID)
{
    InsertTailList(&KeGetCurrentThread()->ApcState.ApcListHead[KernelMode], &Completion);
    DeliverCompletion();
}

int main(void)
{
    PKTHREAD Thread = KeGetCurrentThread();

    InitializeListHead(&Thread->ApcState.ApcListHead[KernelMode]);
    InitializeListHead(&Thread->ApcState.ApcListHead[UserMode]);
    MI_RW_INIT(&Lock);

    /* Nothing is held: it runs at once */
    QueueCompletion();
    HOST_CHECK(Completions == 1 && Blocked == 0);

    MI_RW_ACQUIRE_EXCLUSIVE(&Lock);
    QueueCompletion();
    HOST_CHECK(Completions == 1);
    MI_RW_RELEASE_EXCLUSIVE(&Lock);
    HOST_CHECK(Completions == 2 && Blocked == 0);

    /* A reader deadlocks the same way once a writer waits behind it */
    MI_RW_ACQUIRE_SHARED(&Lock);
    QueueCompletion();
    HOST_CHECK(Completions == 2);
    MI_RW_RELEASE_SHARED(&Lock);
    HOST_CHECK(Completions == 3 && Blocked == 0);

    /* The completion waits for the last lock */
    MI_RW_ACQUIRE_SHARED(&Lock);
    KeEnterGuardedRegion();
    QueueCompletion();
    MI_RW_RELEASE_SHARED(&Lock);
    HOST_CHECK(Completions == 3);
    KeLeaveGuardedRegion();
    HOST_CHECK(Completions == 4 && Blocked == 0);

    HOST_CHECK(Thread->KernelApcDisable == 0 && Thread->SpecialApcDisable == 0 && Lock.Readers.Ptr == NULL);
    return HOST_CHECK_DONE();
}
