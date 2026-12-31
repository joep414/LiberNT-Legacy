/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Waiting for a network change costs nothing while tcpip signals the changes waited for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../hostwdk/include/hostcheck.h"

#define WINAPI
#define TRUE 1
#define FALSE 0
#define INFINITE 0xFFFFFFFFu
#define WAIT_OBJECT_0 0u
#define WAIT_TIMEOUT 258u
#define ERROR_SUCCESS 0
#define ERROR_INVALID_PARAMETER 87
#define STATUS_SUCCESS 0
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define HeapFree(h, f, p) free(p)
#define GetProcessHeap() 0

/* Values of ip/tcp/ndis tables from wine/nsi.h */
#define NSI_IP_INTERFACE_TABLE 7
#define NSI_IP_UNICAST_TABLE 10
#define NSI_IP_NEIGHBOUR_TABLE 11
#define NSI_IP_FORWARD_TABLE 16

typedef int BOOL, NTSTATUS;
typedef unsigned int UINT, DWORD, ULONG;
typedef int LONG;
typedef void *HANDLE;
typedef struct { unsigned char Id; } NPI_MODULEID;
typedef struct { int Internal; } OVERLAPPED;
typedef int CRITICAL_SECTION;
typedef int IO_STATUS_BLOCK;

unsigned int HostChecks, HostCheckFailures;
static const NPI_MODULEID NPI_MS_IPV4_MODULEID = { 4 }, NPI_MS_IPV6_MODULEID = { 6 }, NPI_MS_TCP_MODULEID = { 1 };

struct nsi_notification
{
    struct nsi_notification *next;
    NPI_MODULEID module;
    UINT table;
    OVERLAPPED *overlapped;
    ULONG hash;
};

struct nsi_table_state
{
    NPI_MODULEID module;
    UINT table;
    DWORD error;
    ULONG hash;
};

static CRITICAL_SECTION notification_cs;
static struct nsi_notification *notifications;
static HANDLE notification_wake = (HANDLE)1, notification_stop = (HANDLE)2, change_event = (HANDLE)3, change_file;
static BOOL change_pending, change_unavailable;

static struct { DWORD Result; DWORD Timeout; } Steps[8];
static UINT StepCount, Step, Hashes, Completed;
static ULONG CurrentHash = 1;
static BOOL Locked, Snapshot;

static BOOL module_equal(const NPI_MODULEID *a, const NPI_MODULEID *b) { return a->Id == b->Id; }
static void EnterCriticalSection(CRITICAL_SECTION *cs) { HOST_CHECK(!Locked); Locked = TRUE; }
static void LeaveCriticalSection(CRITICAL_SECTION *cs) { HOST_CHECK(Locked); Locked = FALSE; }
static void enterInterfaceSnapshot(void) { HOST_CHECK(Locked && !Snapshot); Snapshot = TRUE; }
static void leaveInterfaceSnapshot(void) { HOST_CHECK(Locked && Snapshot); Snapshot = FALSE; }
static int NtCancelIoFile(HANDLE file, IO_STATUS_BLOCK *iosb) { return 0; }
static int NtClose(HANDLE file) { return 0; }
static void change_request(void) { if (!change_unavailable) change_pending = TRUE; }
static void complete_notification(struct nsi_notification *notification, NTSTATUS status) { Completed++; }
static DWORD table_hash(const NPI_MODULEID *module, UINT table, ULONG *result) { Hashes++; *result = CurrentHash; return 0; }

static DWORD WaitForMultipleObjects(DWORD count, const HANDLE *handles, BOOL all, DWORD timeout)
{
    HOST_CHECK(!Locked && !Snapshot);
    HOST_CHECK(count == (change_pending ? 3 : 2));
    HOST_CHECK(Step < StepCount);
    HOST_CHECK(Steps[Step].Timeout == timeout);
    return Steps[Step++].Result;
}

#include "nsi-change-wait.h"

static void Wait(const NPI_MODULEID *module, UINT table)
{
    struct nsi_notification *notification = calloc(1, sizeof(*notification));

    notification->module = *module;
    notification->table = table;
    notification->hash = CurrentHash;
    notification->next = notifications;
    notifications = notification;
}

static void Run(DWORD timeout, DWORD result, UINT completed)
{
    Steps[0].Timeout = timeout;
    Steps[0].Result = result;
    Steps[1].Timeout = completed && !notifications->next && change_pending ? INFINITE : timeout;
    Steps[1].Result = WAIT_OBJECT_0;
    StepCount = 2;
    Step = Hashes = Completed = 0;
    if (completed)
        CurrentHash++;
    notification_worker(NULL);
    HOST_CHECK(Step == 2);
    HOST_CHECK(Completed == completed);
    change_pending = FALSE;
}

int main(void)
{
    static const struct { const NPI_MODULEID *Module; UINT Table; } Signalled[] =
    {
        { &NPI_MS_IPV4_MODULEID, NSI_IP_INTERFACE_TABLE }, { &NPI_MS_IPV4_MODULEID, NSI_IP_UNICAST_TABLE },
        { &NPI_MS_IPV4_MODULEID, NSI_IP_FORWARD_TABLE }, { &NPI_MS_IPV6_MODULEID, NSI_IP_INTERFACE_TABLE },
        { &NPI_MS_IPV6_MODULEID, NSI_IP_UNICAST_TABLE }, { &NPI_MS_IPV6_MODULEID, NSI_IP_FORWARD_TABLE }
    };
    static const struct { const NPI_MODULEID *Module; UINT Table; } Polled[] =
    {
        { &NPI_MS_IPV6_MODULEID, NSI_IP_NEIGHBOUR_TABLE }, { &NPI_MS_IPV4_MODULEID, NSI_IP_NEIGHBOUR_TABLE },
        { &NPI_MS_TCP_MODULEID, NSI_IP_INTERFACE_TABLE }
    };
    UINT i;

    for (i = 0; i < ARRAY_SIZE(Signalled); i++)
    {
        Wait(Signalled[i].Module, Signalled[i].Table);
        change_pending = TRUE;
        Run(INFINITE, WAIT_OBJECT_0 + 2, 1);
        HOST_CHECK(notifications == NULL);
    }

    for (i = 0; i < ARRAY_SIZE(Polled); i++)
    {
        Wait(&NPI_MS_IPV4_MODULEID, NSI_IP_UNICAST_TABLE);
        Wait(Polled[i].Module, Polled[i].Table);
        change_pending = TRUE;
        Run(1000, WAIT_TIMEOUT, 0);
        CurrentHash++;
        Steps[0].Timeout = 1000;
        Steps[0].Result = WAIT_TIMEOUT;
        Steps[1].Timeout = INFINITE;
        Step = Completed = 0;
        notification_worker(NULL);
        HOST_CHECK(Completed == 2);
        HOST_CHECK(notifications == NULL);
        change_pending = FALSE;
    }

    change_unavailable = TRUE;
    Wait(&NPI_MS_IPV4_MODULEID, NSI_IP_UNICAST_TABLE);
    Run(1000, WAIT_TIMEOUT, 0);
    return HOST_CHECK_DONE();
}
