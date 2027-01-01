/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Calls on one context handle run in the order in which they came
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The host C library declares its own socket types */
#define fd_set host_fd_set
#define select host_select
#define u_long host_u_long
#define timeval host_timeval
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#undef fd_set
#undef select
#undef u_long
#undef timeval
#undef FD_CLR
#undef FD_ISSET
#undef FD_SET
#undef FD_SETSIZE
#undef FD_ZERO

#include "dll/win32/rpcrt4/rpc_assoc.c"
#include <hostcheck.h>

#define CALLS 3

static pthread_mutex_t Mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static int Sleeping, Woken;
static BOOL GateOpen;
static int Order[CALLS + 1], Ran;
static RpcAssoc Assoc;
static UUID Uuid;
static int Guard;

int ros_dbg_log(enum __wine_debug_class cls, struct __wine_debug_channel *ch, const char *file, const char *func,
                const int line, const char *format, ...)
{
    return 0;
}

const char *wine_dbg_sprintf(const char *format, ...) { return ""; }

BOOL RPCRT4_IsThreadContextHandleLocked(NDR_SCONTEXT SContext) { return FALSE; }

RPC_STATUS WINAPI UuidCreate(UUID *New)
{
    New->Data1 = 1;
    return RPC_S_OK;
}

int WINAPI UuidIsNil(UUID *Checked, RPC_STATUS *Status)
{
    *Status = RPC_S_OK;
    return Checked->Data1 == 0;
}

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { pthread_mutex_lock(&Mutex); }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { pthread_mutex_unlock(&Mutex); }

/* A condition variable holds the number of its wakes. A woken thread runs again only when the gate opens. */
VOID WINAPI InitializeConditionVariable(PCONDITION_VARIABLE Variable) { Variable->Ptr = NULL; }

BOOL WINAPI SleepConditionVariableCS(PCONDITION_VARIABLE Variable, PCRITICAL_SECTION Section, DWORD Timeout)
{
    ULONG_PTR Wakes = (ULONG_PTR)Variable->Ptr;

    Sleeping++;
    pthread_cond_broadcast(&Changed);
    while (Wakes == (ULONG_PTR)Variable->Ptr || !GateOpen)
        pthread_cond_wait(&Changed, &Mutex);
    Sleeping--;
    return TRUE;
}

VOID WINAPI WakeConditionVariable(PCONDITION_VARIABLE Variable)
{
    Variable->Ptr = (PVOID)((ULONG_PTR)Variable->Ptr + 1);
    Woken++;
    pthread_cond_broadcast(&Changed);
}

static void *Call(void *Number)
{
    NDR_SCONTEXT Context;
    BOOL Locked = FALSE;

    HOST_CHECK(RpcServerAssoc_FindContextHandle(&Assoc, &Uuid, &Guard, TRUE, &Context, &Locked) == RPC_S_OK);
    HOST_CHECK(Locked);
    pthread_mutex_lock(&Mutex);
    Order[Ran++] = (int)(ULONG_PTR)Number;
    pthread_mutex_unlock(&Mutex);
    RpcServerAssoc_ReleaseContextHandle(&Assoc, Context, TRUE);
    return NULL;
}

static void WaitForSleepers(int Count)
{
    pthread_mutex_lock(&Mutex);
    while (Sleeping < Count)
        pthread_cond_wait(&Changed, &Mutex);
    pthread_mutex_unlock(&Mutex);
}

/* Until the call waits as well or has run */
static void WaitForLastCall(void)
{
    pthread_mutex_lock(&Mutex);
    while (Sleeping < CALLS + 1 && !Ran)
        pthread_cond_wait(&Changed, &Mutex);
    GateOpen = TRUE;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Mutex);
}

static void *Announce(void *Number)
{
    Call(Number);
    pthread_mutex_lock(&Mutex);
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Mutex);
    return NULL;
}

int main(void)
{
    pthread_t Threads[CALLS + 1];
    NDR_SCONTEXT Context, Again;
    BOOL Locked = FALSE;
    int i;

    list_init(&Assoc.context_handle_list);
    HOST_CHECK(RpcServerAssoc_AllocateContextHandle(&Assoc, &Guard, &Context) == RPC_S_OK);
    HOST_CHECK(RpcServerAssoc_UpdateContextHandle(&Assoc, Context, &Guard, NULL) == RPC_S_OK);
    RpcContextHandle_GetUuid(Context, &Uuid);

    /* One call after the other finds the handle in use */
    for (i = 0; i < CALLS; i++)
    {
        pthread_create(&Threads[i], NULL, Announce, (void *)(ULONG_PTR)i);
        WaitForSleepers(i + 1);
    }

    /* The first one may go on but does not run yet when the next call comes, as a client that polls sends it */
    RpcServerAssoc_ReleaseContextHandle(&Assoc, Context, TRUE);
    HOST_CHECK_MSG(Woken == 1, "%d waiting calls were woken", Woken);
    pthread_create(&Threads[CALLS], NULL, Announce, (void *)(ULONG_PTR)CALLS);
    WaitForLastCall();

    for (i = 0; i <= CALLS; i++)
        pthread_join(Threads[i], NULL);
    HOST_CHECK(Ran == CALLS + 1);
    for (i = 0; i < Ran; i++)
        HOST_CHECK_MSG(Order[i] == i, "call %d ran as number %d", Order[i], i);

    /* Without a waiting call the handle is free again */
    HOST_CHECK(RpcServerAssoc_FindContextHandle(&Assoc, &Uuid, &Guard, TRUE, &Again, &Locked) == RPC_S_OK);
    HOST_CHECK(Locked && Again == Context && !Sleeping);
    HOST_CHECK(RpcServerAssoc_ReleaseContextHandle(&Assoc, Again, TRUE) == 1);
    HOST_CHECK(RpcServerAssoc_ReleaseContextHandle(&Assoc, Context, FALSE) == 0);
    return HOST_CHECK_DONE();
}
