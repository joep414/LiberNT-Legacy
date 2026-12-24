/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A change of the link state reaches the waiters for configuration changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include "../hostwdk/include/hostcheck.h"

typedef void *PVOID;
typedef void VOID;
typedef unsigned char BOOLEAN;
typedef uint32_t UINT, ULONG;
typedef uint64_t ULONG64;
#define TRUE 1
#define FALSE 0
#define LAN_STATE_OPENING 0
#define LAN_STATE_RESETTING 1
#define LAN_STATE_STARTED 2
#define LAN_STATE_STOPPED 3
#define NDIS_LINK_SPEED_UNKNOWN (~0ULL)
#define IP_DEFAULT_LINK_SPEED 100000

typedef struct { ULONG Address; } IP_ADDRESS;
typedef struct { IP_ADDRESS Unicast; ULONG64 TransmitLinkSpeed; UINT Speed, MTU; } IP_INTERFACE, *PIP_INTERFACE;
typedef struct { BOOLEAN CompletingReset; ULONG64 LinkSpeed; UINT Speed, MTU, State; } LAN_ADAPTER, *PLAN_ADAPTER;
typedef struct { UINT State; PLAN_ADAPTER Adapter; PIP_INTERFACE Interface; } RECONFIGURE_CONTEXT, *PRECONFIGURE_CONTEXT;

unsigned int HostChecks, HostCheckFailures;
static LAN_ADAPTER Adapter = { FALSE, 1000000, 0, 1500, LAN_STATE_STOPPED };
static IP_INTERFACE Interface;
static UINT LinkState, Signals, SignalledState;

#define AddrIsUnspecified(a) ((a)->Address == 0)
static void ReadIpConfiguration(PIP_INTERFACE IF) { }
static void NBInvalidateNeighborsForInterface(PIP_INTERFACE IF) { }
static void TCPUpdateInterfaceIPInformation(PIP_INTERFACE IF) { }
static void TCPUpdateInterfaceLinkStatus(PIP_INTERFACE IF) { LinkState = Adapter.State; }
static void TiSignalChange(void) { Signals++; SignalledState = LinkState; }

#include "media-signal.h"

static void Change(UINT State)
{
    RECONFIGURE_CONTEXT Context = { State, &Adapter, &Interface };

    Signals = 0;
    HOST_CHECK(ReconfigureAdapter(&Context));
    HOST_CHECK(Adapter.State == State);
    HOST_CHECK(Signals == 1);
    HOST_CHECK(SignalledState == State);
}

int main(void)
{
    Change(LAN_STATE_STARTED);
    Change(LAN_STATE_STOPPED);
    Change(LAN_STATE_STARTED);
    return HOST_CHECK_DONE();
}
