/*
 * PROJECT:     LiberNT Intel Quark Ethernet driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Intel Quark X1000 10/100 Ethernet NDIS 6 miniport definitions
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

#include <ntifs.h>
#include <ndis.h>
#include <ifdef.h>
#include <ipifcons.h>

#define NDEBUG
#include <libernt/debug.h>

#include "stmachw.h"

#define STMAC_TAG                   'cMtS'
#define STMAC_DRIVER_VERSION        0x0100
#define STMAC_MTU                   1500
#define STMAC_MAX_MULTICAST         32
#define STMAC_LINK_SPEED_10M        10000000ULL
#define STMAC_LINK_SPEED_100M       100000000ULL
#define STMAC_RX_DEFAULT            256
#define STMAC_TX_DEFAULT            128
#define STMAC_RING_MIN              16
#define STMAC_RING_MAX              1024
#define STMAC_BUFFER_STRIDE         2048
#define STMAC_BUFFERS_PER_BLOCK     32
#define STMAC_BLOCK_SIZE            (STMAC_BUFFER_STRIDE * STMAC_BUFFERS_PER_BLOCK)
#define STMAC_LINK_POLL_MS          1000
#define STMAC_RESET_POLLS           10000
#define STMAC_GMII_POLLS            10000
#define STMAC_PHY_RESET_POLLS       500
#define STMAC_PCI_COMMAND           4
#define STMAC_PCI_BUS_MASTER        0x0004

#define STMAC_MAC_OPTIONS (NDIS_MAC_OPTION_COPY_LOOKAHEAD_DATA | \
                           NDIS_MAC_OPTION_TRANSFERS_NOT_PEND | \
                           NDIS_MAC_OPTION_NO_LOOPBACK)
#define STMAC_SUPPORTED_FILTERS (NDIS_PACKET_TYPE_DIRECTED | \
                                 NDIS_PACKET_TYPE_MULTICAST | \
                                 NDIS_PACKET_TYPE_ALL_MULTICAST | \
                                 NDIS_PACKET_TYPE_BROADCAST | \
                                 NDIS_PACKET_TYPE_PROMISCUOUS)

typedef enum _STMAC_STATE
{
    StmacStatePaused,
    StmacStateRunning,
    StmacStatePausing
} STMAC_STATE;

typedef struct _STMAC_BLOCK
{
    PVOID VirtualAddress;
    NDIS_PHYSICAL_ADDRESS PhysicalAddress;
} STMAC_BLOCK, *PSTMAC_BLOCK;

typedef struct _STMAC_RX_SLOT
{
    PUCHAR VirtualAddress;
    ULONG PhysicalAddress;
    PMDL Mdl;
    PNET_BUFFER_LIST NetBufferList;
    BOOLEAN Indicated;
} STMAC_RX_SLOT, *PSTMAC_RX_SLOT;

typedef struct _STMAC_TX_SLOT
{
    PUCHAR VirtualAddress;
    ULONG PhysicalAddress;
    ULONG Length;
} STMAC_TX_SLOT, *PSTMAC_TX_SLOT;

typedef struct _STMAC_ADAPTER
{
    NDIS_HANDLE MiniportHandle;
    NDIS_HANDLE InterruptHandle;
    NDIS_HANDLE DmaHandle;
    NDIS_HANDLE LinkTimer;

    PUCHAR Registers;
    ULONG RegisterLength;
    NDIS_PHYSICAL_ADDRESS RegisterPhysical;

    STMAC_STATE State;
    BOOLEAN HardwareFailed;

    NDIS_SPIN_LOCK RxLock;
    NDIS_HANDLE RxNblPool;
    ULONG RxCount;
    PSTMAC_DESCRIPTOR RxRing;
    NDIS_PHYSICAL_ADDRESS RxRingPhysical;
    PSTMAC_RX_SLOT RxSlots;
    ULONG RxNext;
    ULONG RxOutstanding;

    NDIS_SPIN_LOCK TxLock;
    ULONG TxCount;
    PSTMAC_DESCRIPTOR TxRing;
    NDIS_PHYSICAL_ADDRESS TxRingPhysical;
    PSTMAC_TX_SLOT TxSlots;
    ULONG TxHead;
    ULONG TxTail;
    ULONG TxFree;
    PNET_BUFFER_LIST TxQueueHead;
    PNET_BUFFER_LIST TxQueueTail;

    PSTMAC_BLOCK Blocks;
    ULONG BlockCount;

    STMAC_SPEED_DUPLEX SpeedDuplex;
    ULONG PhyAddress;
    ULONG PhyId;
    STMAC_LINK Link;

    UCHAR PermanentAddress[STMAC_ETH_ADDRESS_LENGTH];
    UCHAR CurrentAddress[STMAC_ETH_ADDRESS_LENGTH];
    UCHAR MulticastList[STMAC_MAX_MULTICAST][STMAC_ETH_ADDRESS_LENGTH];
    ULONG MulticastCount;
    ULONG PacketFilter;
    ULONG Lookahead;

    ULONG64 TxPackets;
    ULONG64 TxBytes;
    ULONG64 TxErrors;
    ULONG64 RxPackets;
    ULONG64 RxBytes;
    ULONG64 RxErrors;
    ULONG64 RxNoBuffer;
} STMAC_ADAPTER, *PSTMAC_ADAPTER;
