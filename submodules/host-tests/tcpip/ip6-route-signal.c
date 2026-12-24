/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A change of the IPv6 routes reaches the waiters for configuration changes, a running lifetime does not
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <string.h>
#include "lwip/netif.h"
#include "lwip/nd6.h"
#include "lwip/priv/nd6_priv.h"
#include "../hostwdk/include/hostcheck.h"

typedef void *PVOID;
typedef void VOID;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef uint32_t ULONG;
#define TRUE 1
#define FALSE 0
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define RtlZeroMemory(p, s) memset(p, 0, s)
#define RtlCopyMemory memcpy
#define MIB_IPPROTO_LOCAL 2
#define MIB_IPPROTO_NETMGMT 3
#define NlroManual 0
#define NlroWellKnown 1
#define NlroRouterAdvertisement 3

typedef struct { ULONG Index, AddressLength; } IP_INTERFACE, *PIP_INTERFACE;
typedef struct { ULONG NumRoutes; } IP6_STATISTICS;
typedef struct { ULONG Version, Needed; } IP6_TABLE_HEADER;
typedef struct
{
    ULONG Index;
    UCHAR Prefix[16];
    ULONG PrefixLength;
    UCHAR NextHop[16];
    ULONG Metric, Protocol, Origin, ValidLifetime, PreferredLifetime;
    UCHAR Loopback, Autoconfigure, Publish, Immortal;
} IP6_ROUTE_ROW;

struct lib_ip6_query
{
    ULONG TableId;
    PUCHAR Buffer;
    ULONG Length;
    ULONG Count;
    ULONG Needed;
    IP6_STATISTICS *Statistics;
    ULONG *RouteDigest;
};

unsigned int HostChecks, HostCheckFailures;
struct nd6_router_list_entry default_router_list[LWIP_ND6_NUM_ROUTERS];
struct nd6_prefix_list_entry prefix_list[LWIP_ND6_NUM_PREFIXES];
struct netif *netif_list;
static struct nd6_neighbor_cache_entry Router;
static IP_INTERFACE Interface = { 2, 6 }, Second = { 3, 6 };
static struct netif Card, SecondCard;
static IP6_ROUTE_ROW Static;
static unsigned int Signals;

static void TiSignalChange(void) { Signals++; }
static void LibIP6QueryConfigRoutes(struct lib_ip6_query *Query, struct netif *Netif);

#include "ip6-route-signal.h"

static void LibIP6QueryConfigRoutes(struct lib_ip6_query *Query, struct netif *Netif)
{
    if (Static.Index && Netif == &Card)
        LibIP6Emit(Query, &Static, sizeof(Static));
}

static void Tick(unsigned int Expected)
{
    Signals = 0;
    LibIP6SignalRouteChanges();
    HOST_CHECK(Signals == Expected);
    LibIP6SignalRouteChanges();
    HOST_CHECK(Signals == Expected);
}

int main(void)
{
    Card.state = &Interface;
    SecondCard.state = &Second;
    netif_list = &Card;
    LibIP6SignalRouteChanges();
    Tick(0);

    IP6_ADDR(&Router.next_hop_address, PP_HTONL(0xfe800000UL), 0, 0, PP_HTONL(1));
    Router.netif = &Card;
    default_router_list[0].neighbor_entry = &Router;
    default_router_list[0].invalidation_timer = 1800;
    Tick(1);
    default_router_list[0].invalidation_timer = 1799;
    Tick(0);
    IP6_ADDR(&Router.next_hop_address, PP_HTONL(0xfe800000UL), 0, 0, PP_HTONL(2));
    Tick(1);
    default_router_list[0].neighbor_entry = NULL;
    Tick(1);

    IP6_ADDR(&prefix_list[0].prefix, PP_HTONL(0x20010db8UL), 0, 0, 0);
    prefix_list[0].netif = &Card;
    prefix_list[0].invalidation_timer = 600;
    Tick(1);
    prefix_list[0].invalidation_timer = 599;
    Tick(0);
    prefix_list[0].invalidation_timer = 0;
    Tick(1);

    Static.Index = 2;
    Static.PrefixLength = 48;
    Static.ValidLifetime = Static.PreferredLifetime = 30;
    Tick(1);
    Static.ValidLifetime = Static.PreferredLifetime = 29;
    Tick(0);
    Static.Metric = 5;
    Tick(1);
    Static.Index = 0;
    Tick(1);

    Card.next = &SecondCard;
    Tick(1);
    SecondCard.state = NULL;
    Tick(1);
    return HOST_CHECK_DONE();
}
