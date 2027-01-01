/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The thread that asks for notifications stops before the service is told that nobody wants them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <pthread.h>
#include <unistd.h>
/* The exception support of the host tests names it, the source does not */
typedef int NTSTATUS;
#include "dll/win32/wlanapi/notification.c"
#include <hostcheck.h>

/* The service answers one call on a handle at a time. This many polls may pass a call that waits for its turn. */
#define MOST_POLLS 25

static pthread_mutex_t Mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static pthread_t Poller;
static DWORD (WINAPI *PollerRoutine)(LPVOID);
static BOOL PollerRuns;
static int Polls, Overtaken;
static DWORD Source, NextResult;
static int Handle;

int ros_dbg_log(enum __wine_debug_class cls, struct __wine_debug_channel *ch, const char *file, const char *func,
                const int line, const char *format, ...)
{
    return 0;
}

HANDLE WINAPI GetProcessHeap(VOID) { return NULL; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return calloc(1, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block) { free(Block); return TRUE; }
VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { }
VOID WINAPI AcquireSRWLockShared(PSRWLOCK Lock) { }
VOID WINAPI ReleaseSRWLockShared(PSRWLOCK Lock) { }
DWORD WINAPI GetLastError(VOID) { return ERROR_SUCCESS; }
BOOL WINAPI CloseHandle(HANDLE Object) { return TRUE; }
VOID WINAPI WlanFreeMemory(PVOID Memory) { free(Memory); }

static void *RunPoller(void *Parameter)
{
    PollerRoutine(Parameter);
    pthread_mutex_lock(&Mutex);
    PollerRuns = FALSE;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Mutex);
    return NULL;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Security, SIZE_T Stack, LPTHREAD_START_ROUTINE Routine,
                           LPVOID Parameter, DWORD Flags, LPDWORD Id)
{
    PollerRoutine = Routine;
    PollerRuns = TRUE;
    pthread_create(&Poller, NULL, RunPoller, Parameter);
    return (HANDLE)&Poller;
}

DWORD WINAPI WaitForSingleObject(HANDLE Object, DWORD Timeout)
{
    pthread_join(Poller, NULL);
    return WAIT_OBJECT_0;
}

DWORD __cdecl _RpcAsyncGetNotification(WLANSVC_RPC_HANDLE Client, PWLAN_NOTIFICATION_DATA *Data)
{
    DWORD Result;

    usleep(1000);
    pthread_mutex_lock(&Mutex);
    Polls++;
    Result = Source == WLAN_NOTIFICATION_SOURCE_NONE ? ERROR_INVALID_STATE : ERROR_TIMEOUT;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Mutex);
    return Result;
}

DWORD __cdecl _RpcRegisterNotification(WLANSVC_RPC_HANDLE Client, DWORD NewSource, LPDWORD Previous)
{
    int First;

    pthread_mutex_lock(&Mutex);
    First = Polls;
    /* A poll that is under way may end, those after it pass this call */
    while (NewSource == WLAN_NOTIFICATION_SOURCE_NONE && PollerRuns && Polls - First < MOST_POLLS)
        pthread_cond_wait(&Changed, &Mutex);
    Overtaken = Polls - First;
    *Previous = Source;
    if (NextResult == ERROR_SUCCESS)
        Source = NewSource;
    pthread_mutex_unlock(&Mutex);
    return NextResult;
}

static VOID WINAPI Notify(PWLAN_NOTIFICATION_DATA Data, PVOID Context) { }

static void Register(void)
{
    DWORD Previous = 1;

    HOST_CHECK(WlanRegisterNotificationImpl(&Handle, WLAN_NOTIFICATION_SOURCE_ACM, FALSE, Notify, NULL, &Previous) == ERROR_SUCCESS);
    HOST_CHECK(Previous == WLAN_NOTIFICATION_SOURCE_NONE);
    pthread_mutex_lock(&Mutex);
    Polls = 0;
    while (Polls < 2)
        pthread_cond_wait(&Changed, &Mutex);
    pthread_mutex_unlock(&Mutex);
}

int main(void)
{
    DWORD Previous = 0;

    Register();
    HOST_CHECK(WlanRegisterNotificationImpl(&Handle, WLAN_NOTIFICATION_SOURCE_NONE, FALSE, NULL, NULL, &Previous) == ERROR_SUCCESS);
    HOST_CHECK_MSG(Overtaken <= 1, "%d polls passed the call that ends the notifications", Overtaken);
    HOST_CHECK(Previous == WLAN_NOTIFICATION_SOURCE_ACM);
    HOST_CHECK(!PollerRuns && !NotifListHead && Source == WLAN_NOTIFICATION_SOURCE_NONE);

    Register();
    WlanStopNotificationThread(&Handle);
    HOST_CHECK_MSG(Overtaken <= 1, "%d polls passed the call that closes the handle", Overtaken);
    HOST_CHECK(!PollerRuns && !NotifListHead && Source == WLAN_NOTIFICATION_SOURCE_NONE);

    /* The service does not answer any more: nothing is left behind, and the caller hears of it */
    Register();
    NextResult = RPC_S_SERVER_UNAVAILABLE;
    HOST_CHECK(WlanRegisterNotificationImpl(&Handle, WLAN_NOTIFICATION_SOURCE_NONE, FALSE, NULL, NULL, &Previous) == RPC_S_SERVER_UNAVAILABLE);
    HOST_CHECK(!PollerRuns && !NotifListHead);
    return HOST_CHECK_DONE();
}
