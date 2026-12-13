/*
 * PROJECT:     LiberNT Intel Quark Ethernet driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Intel Quark X1000 10/100 Ethernet NDIS 6 miniport
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include "stmac.h"

static NDIS_HANDLE StmacDriverHandle;

static const NDIS_OID StmacSupportedOids[] =
{
    OID_GEN_SUPPORTED_LIST,
    OID_GEN_HARDWARE_STATUS,
    OID_GEN_MEDIA_SUPPORTED,
    OID_GEN_MEDIA_IN_USE,
    OID_GEN_PHYSICAL_MEDIUM,
    OID_GEN_MAXIMUM_LOOKAHEAD,
    OID_GEN_CURRENT_LOOKAHEAD,
    OID_GEN_MAXIMUM_FRAME_SIZE,
    OID_GEN_MAXIMUM_TOTAL_SIZE,
    OID_GEN_TRANSMIT_BLOCK_SIZE,
    OID_GEN_RECEIVE_BLOCK_SIZE,
    OID_GEN_LINK_SPEED,
    OID_GEN_LINK_STATE,
    OID_GEN_VENDOR_ID,
    OID_GEN_VENDOR_DESCRIPTION,
    OID_GEN_DRIVER_VERSION,
    OID_GEN_VENDOR_DRIVER_VERSION,
    OID_GEN_CURRENT_PACKET_FILTER,
    OID_GEN_MAC_OPTIONS,
    OID_GEN_MEDIA_CONNECT_STATUS,
    OID_GEN_XMIT_OK,
    OID_GEN_RCV_OK,
    OID_GEN_XMIT_ERROR,
    OID_GEN_RCV_ERROR,
    OID_GEN_RCV_NO_BUFFER,
    OID_802_3_PERMANENT_ADDRESS,
    OID_802_3_CURRENT_ADDRESS,
    OID_802_3_MULTICAST_LIST,
    OID_802_3_MAXIMUM_LIST_SIZE,
};

static ULONG
StmacRead(
    _In_ PSTMAC_ADAPTER Adapter,
    _In_ ULONG Offset)
{
    ASSERT(Adapter->Registers != NULL);
    ASSERT(Offset + sizeof(ULONG) <= Adapter->RegisterLength);
    return READ_REGISTER_ULONG((PULONG)(Adapter->Registers + Offset));
}

static VOID
StmacWrite(
    _In_ PSTMAC_ADAPTER Adapter,
    _In_ ULONG Offset,
    _In_ ULONG Value)
{
    ASSERT(Adapter->Registers != NULL);
    ASSERT(Offset + sizeof(ULONG) <= Adapter->RegisterLength);
    WRITE_REGISTER_ULONG((PULONG)(Adapter->Registers + Offset), Value);
}

static BOOLEAN
StmacGmiiWait(
    _In_ PSTMAC_ADAPTER Adapter)
{
    ULONG Poll;

    for (Poll = 0; Poll < STMAC_GMII_POLLS; Poll++)
    {
        if (!(StmacRead(Adapter, STMAC_MAC_GMII_ADDRESS) & STMAC_GMII_BUSY))
            return TRUE;
        NdisStallExecution(1);
    }
    return FALSE;
}

static BOOLEAN
StmacPhyRead(
    _In_ PSTMAC_ADAPTER Adapter,
    _In_ ULONG Phy,
    _In_ ULONG Register,
    _Out_ PUSHORT Value)
{
    *Value = 0xFFFF;
    if (!StmacGmiiWait(Adapter))
        return FALSE;
    StmacWrite(Adapter, STMAC_MAC_GMII_ADDRESS, StmacGmiiCommand(Phy, Register, FALSE));
    if (!StmacGmiiWait(Adapter))
        return FALSE;
    *Value = (USHORT)StmacRead(Adapter, STMAC_MAC_GMII_DATA);
    return TRUE;
}

static BOOLEAN
StmacPhyWrite(
    _In_ PSTMAC_ADAPTER Adapter,
    _In_ ULONG Phy,
    _In_ ULONG Register,
    _In_ USHORT Value)
{
    if (!StmacGmiiWait(Adapter))
        return FALSE;
    StmacWrite(Adapter, STMAC_MAC_GMII_DATA, Value);
    StmacWrite(Adapter, STMAC_MAC_GMII_ADDRESS, StmacGmiiCommand(Phy, Register, TRUE));
    return StmacGmiiWait(Adapter);
}

static NDIS_STATUS
StmacProbePhy(
    _In_ PSTMAC_ADAPTER Adapter)
{
    USHORT Id1;
    USHORT Id2;
    ULONG Phy;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    for (Phy = 0; Phy < STMAC_PHY_ADDRESSES; Phy++)
    {
        if (!StmacPhyRead(Adapter, Phy, STMAC_MII_PHYID1, &Id1) ||
            !StmacPhyRead(Adapter, Phy, STMAC_MII_PHYID2, &Id2))
        {
            return NDIS_STATUS_HARD_ERRORS;
        }
        if (Id1 == 0xFFFF || (Id1 == 0 && Id2 == 0))
            continue;

        Adapter->PhyAddress = Phy;
        Adapter->PhyId = ((ULONG)Id1 << 16) | Id2;
        return NDIS_STATUS_SUCCESS;
    }
    return NDIS_STATUS_ADAPTER_NOT_FOUND;
}

static NDIS_STATUS
StmacConfigurePhy(
    _In_ PSTMAC_ADAPTER Adapter)
{
    USHORT Control;
    ULONG Poll;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Adapter->PhyAddress < STMAC_PHY_ADDRESSES);

    if (!StmacPhyWrite(Adapter, Adapter->PhyAddress, STMAC_MII_BMCR, STMAC_BMCR_RESET))
        return NDIS_STATUS_HARD_ERRORS;
    for (Poll = 0; Poll < STMAC_PHY_RESET_POLLS; Poll++)
    {
        if (!StmacPhyRead(Adapter, Adapter->PhyAddress, STMAC_MII_BMCR, &Control))
            return NDIS_STATUS_HARD_ERRORS;
        if (!(Control & STMAC_BMCR_RESET))
            break;
        NdisMSleep(1000);
    }
    if (Poll == STMAC_PHY_RESET_POLLS)
        return NDIS_STATUS_HARD_ERRORS;

    if (Adapter->SpeedDuplex == StmacSpeedDuplexAuto)
    {
        if (!StmacPhyWrite(Adapter, Adapter->PhyAddress, STMAC_MII_ANAR,
                           STMAC_ANAR_SELECTOR_8023 | STMAC_ANAR_ABILITIES))
        {
            return NDIS_STATUS_HARD_ERRORS;
        }
        Control = STMAC_BMCR_AUTONEG_ENABLE | STMAC_BMCR_AUTONEG_RESTART;
    }
    else
    {
        Control = StmacForcedControl(Adapter->SpeedDuplex);
    }

    if (!StmacPhyWrite(Adapter, Adapter->PhyAddress, STMAC_MII_BMCR, Control))
        return NDIS_STATUS_HARD_ERRORS;
    return NDIS_STATUS_SUCCESS;
}

static VOID
StmacFillLinkState(
    _In_ PSTMAC_ADAPTER Adapter,
    _Out_ PNDIS_LINK_STATE LinkState)
{
    RtlZeroMemory(LinkState, sizeof(*LinkState));
    LinkState->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    LinkState->Header.Revision = NDIS_LINK_STATE_REVISION_1;
    LinkState->Header.Size = NDIS_SIZEOF_LINK_STATE_REVISION_1;
    LinkState->PauseFunctions = NdisPauseFunctionsUnsupported;
    if (Adapter->Link.Up)
    {
        LinkState->MediaConnectState = MediaConnectStateConnected;
        LinkState->MediaDuplexState = Adapter->Link.FullDuplex ? MediaDuplexStateFull : MediaDuplexStateHalf;
        LinkState->XmitLinkSpeed = Adapter->Link.Speed100 ? STMAC_LINK_SPEED_100M : STMAC_LINK_SPEED_10M;
    }
    else
    {
        LinkState->MediaConnectState = MediaConnectStateDisconnected;
        LinkState->MediaDuplexState = MediaDuplexStateUnknown;
        LinkState->XmitLinkSpeed = NDIS_LINK_SPEED_UNKNOWN;
    }
    LinkState->RcvLinkSpeed = LinkState->XmitLinkSpeed;
}

static VOID
StmacApplyLink(
    _In_ PSTMAC_ADAPTER Adapter)
{
    ULONG Value = StmacRead(Adapter, STMAC_MAC_CONFIGURATION);

    StmacWrite(Adapter, STMAC_MAC_CONFIGURATION, StmacMacConfiguration(Value, &Adapter->Link));
}

static BOOLEAN
StmacQueryLink(
    _In_ PSTMAC_ADAPTER Adapter,
    _Out_ PSTMAC_LINK Link)
{
    USHORT Bmsr;
    USHORT Anar;
    USHORT Anlpar;

    Link->Up = Link->Speed100 = Link->FullDuplex = FALSE;
    if (!StmacPhyRead(Adapter, Adapter->PhyAddress, STMAC_MII_BMSR, &Bmsr) ||
        !StmacPhyRead(Adapter, Adapter->PhyAddress, STMAC_MII_BMSR, &Bmsr))
    {
        return FALSE;
    }

    if (Adapter->SpeedDuplex != StmacSpeedDuplexAuto)
    {
        StmacForcedLink(Bmsr, Adapter->SpeedDuplex, Link);
        return TRUE;
    }

    if (!StmacPhyRead(Adapter, Adapter->PhyAddress, STMAC_MII_ANAR, &Anar) ||
        !StmacPhyRead(Adapter, Adapter->PhyAddress, STMAC_MII_ANLPAR, &Anlpar))
    {
        return FALSE;
    }
    StmacResolveLink(Bmsr, Anar, Anlpar, Link);
    return TRUE;
}

static VOID
StmacIndicateLinkState(
    _In_ PSTMAC_ADAPTER Adapter)
{
    NDIS_STATUS_INDICATION Indication;
    NDIS_LINK_STATE LinkState;

    StmacFillLinkState(Adapter, &LinkState);
    RtlZeroMemory(&Indication, sizeof(Indication));
    Indication.Header.Type = NDIS_OBJECT_TYPE_STATUS_INDICATION;
    Indication.Header.Revision = NDIS_STATUS_INDICATION_REVISION_1;
    Indication.Header.Size = NDIS_SIZEOF_STATUS_INDICATION_REVISION_1;
    Indication.SourceHandle = Adapter->MiniportHandle;
    Indication.StatusCode = NDIS_STATUS_LINK_STATE;
    Indication.StatusBuffer = &LinkState;
    Indication.StatusBufferSize = sizeof(LinkState);
    NdisMIndicateStatusEx(Adapter->MiniportHandle, &Indication);
}

static VOID
NTAPI
StmacLinkTimer(
    _In_ PVOID SystemSpecific1,
    _In_ PVOID FunctionContext,
    _In_ PVOID SystemSpecific2,
    _In_ PVOID SystemSpecific3)
{
    PSTMAC_ADAPTER Adapter = FunctionContext;
    STMAC_LINK Link;

    UNREFERENCED_PARAMETER(SystemSpecific1);
    UNREFERENCED_PARAMETER(SystemSpecific2);
    UNREFERENCED_PARAMETER(SystemSpecific3);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (!StmacQueryLink(Adapter, &Link))
        return;

    NdisDprAcquireSpinLock(&Adapter->TxLock);
    if (Link.Up == Adapter->Link.Up &&
        Link.Speed100 == Adapter->Link.Speed100 &&
        Link.FullDuplex == Adapter->Link.FullDuplex)
    {
        NdisDprReleaseSpinLock(&Adapter->TxLock);
        return;
    }
    Adapter->Link = Link;
    if (Link.Up)
        StmacApplyLink(Adapter);
    NdisDprReleaseSpinLock(&Adapter->TxLock);

    DPRINT1("STMAC: link %s, %u Mbit/s %s duplex\n",
            Link.Up ? "up" : "down",
            Link.Speed100 ? 100 : 10,
            Link.FullDuplex ? "full" : "half");
    StmacIndicateLinkState(Adapter);
}

static VOID
StmacApplyPacketFilter(
    _In_ PSTMAC_ADAPTER Adapter)
{
    ULONG HashHigh = 0;
    ULONG HashLow = 0;
    ULONG Filter = 0;
    ULONG Index;

    if (Adapter->PacketFilter & NDIS_PACKET_TYPE_PROMISCUOUS)
        Filter |= STMAC_FILTER_PROMISCUOUS;
    if (Adapter->PacketFilter & NDIS_PACKET_TYPE_ALL_MULTICAST)
    {
        Filter |= STMAC_FILTER_PASS_MULTICAST;
    }
    else if ((Adapter->PacketFilter & NDIS_PACKET_TYPE_MULTICAST) && Adapter->MulticastCount != 0)
    {
        for (Index = 0; Index < Adapter->MulticastCount; Index++)
            StmacHashAdd(Adapter->MulticastList[Index], &HashHigh, &HashLow);
        Filter |= STMAC_FILTER_HASH_MULTICAST;
    }
    if (!(Adapter->PacketFilter & NDIS_PACKET_TYPE_BROADCAST))
        Filter |= STMAC_FILTER_DISABLE_BROADCAST;

    StmacWrite(Adapter, STMAC_MAC_HASH_HIGH, HashHigh);
    StmacWrite(Adapter, STMAC_MAC_HASH_LOW, HashLow);
    StmacWrite(Adapter, STMAC_MAC_FRAME_FILTER, Filter);
}

static BOOLEAN
StmacSoftwareReset(
    _In_ PSTMAC_ADAPTER Adapter)
{
    ULONG Poll;

    StmacWrite(Adapter, STMAC_DMA_BUS_MODE, STMAC_BUS_SOFTWARE_RESET);
    for (Poll = 0; Poll < STMAC_RESET_POLLS; Poll++)
    {
        if (!(StmacRead(Adapter, STMAC_DMA_BUS_MODE) & STMAC_BUS_SOFTWARE_RESET))
            return TRUE;
        NdisStallExecution(10);
    }
    return FALSE;
}

static VOID
StmacArmRxSlot(
    _In_ PSTMAC_ADAPTER Adapter,
    _In_ ULONG Index)
{
    PSTMAC_DESCRIPTOR Descriptor = &Adapter->RxRing[Index];

    ASSERT(Index < Adapter->RxCount);
    ASSERT(!Adapter->RxSlots[Index].Indicated);

    Descriptor->Buffer1 = Adapter->RxSlots[Index].PhysicalAddress;
    Descriptor->Buffer2 = 0;
    Descriptor->Control = (STMAC_BUFFER_SIZE & STMAC_RDES1_SIZE_MASK) |
                          ((Index == Adapter->RxCount - 1) ? STMAC_RDES1_END_OF_RING : 0);
    KeMemoryBarrier();
    Descriptor->Status = STMAC_DESC_OWN;
}

static VOID
StmacResetRings(
    _In_ PSTMAC_ADAPTER Adapter)
{
    ULONG Index;

    for (Index = 0; Index < Adapter->RxCount; Index++)
    {
        if (Adapter->RxSlots[Index].Indicated)
            Adapter->RxRing[Index].Status = 0;
        else
            StmacArmRxSlot(Adapter, Index);
    }
    Adapter->RxNext = 0;

    RtlZeroMemory((PVOID)Adapter->TxRing, Adapter->TxCount * sizeof(STMAC_DESCRIPTOR));
    Adapter->TxHead = 0;
    Adapter->TxTail = 0;
    Adapter->TxFree = Adapter->TxCount;
    KeMemoryBarrier();
}

static NDIS_STATUS
StmacStartHardware(
    _In_ PSTMAC_ADAPTER Adapter)
{
    ULONG Configuration;

    if (!StmacSoftwareReset(Adapter))
        return NDIS_STATUS_HARD_ERRORS;

    StmacWrite(Adapter, STMAC_DMA_BUS_MODE, STMAC_BUS_FIXED_BURST | (STMAC_BUS_PBL << STMAC_BUS_PBL_SHIFT));
    StmacWrite(Adapter, STMAC_MMC_RX_INTERRUPT_MASK, MAXULONG);
    StmacWrite(Adapter, STMAC_MMC_TX_INTERRUPT_MASK, MAXULONG);
    StmacWrite(Adapter, STMAC_MMC_IPC_INTERRUPT_MASK, MAXULONG);
    StmacWrite(Adapter, STMAC_MAC_INTERRUPT_MASK, STMAC_MAC_INTERRUPT_TIMESTAMP);
    StmacWrite(Adapter, STMAC_MAC_ADDRESS0_HIGH, StmacAddressHigh(Adapter->CurrentAddress));
    StmacWrite(Adapter, STMAC_MAC_ADDRESS0_LOW, StmacAddressLow(Adapter->CurrentAddress));
    StmacApplyPacketFilter(Adapter);

    StmacResetRings(Adapter);
    StmacWrite(Adapter, STMAC_DMA_RX_LIST, Adapter->RxRingPhysical.LowPart);
    StmacWrite(Adapter, STMAC_DMA_TX_LIST, Adapter->TxRingPhysical.LowPart);
    StmacWrite(Adapter, STMAC_DMA_STATUS, STMAC_DMA_STATUS_CLEARABLE);
    StmacWrite(Adapter, STMAC_DMA_OPERATION_MODE,
               STMAC_OPERATION_RX_STORE_FORWARD | STMAC_OPERATION_TX_STORE_FORWARD |
               STMAC_OPERATION_SECOND_FRAME | STMAC_OPERATION_START_TX | STMAC_OPERATION_START_RX);

    Configuration = StmacMacConfiguration(STMAC_CONFIG_TX_ENABLE | STMAC_CONFIG_RX_ENABLE, &Adapter->Link);
    StmacWrite(Adapter, STMAC_MAC_CONFIGURATION, Configuration);
    Adapter->HardwareFailed = FALSE;
    return NDIS_STATUS_SUCCESS;
}

static VOID
StmacStopHardware(
    _In_ PSTMAC_ADAPTER Adapter)
{
    if (Adapter->Registers == NULL)
        return;

    StmacWrite(Adapter, STMAC_DMA_INTERRUPT_ENABLE, 0);
    StmacWrite(Adapter, STMAC_MAC_CONFIGURATION,
               StmacRead(Adapter, STMAC_MAC_CONFIGURATION) & ~(STMAC_CONFIG_TX_ENABLE | STMAC_CONFIG_RX_ENABLE));
    StmacWrite(Adapter, STMAC_DMA_OPERATION_MODE, 0);
    if (!StmacSoftwareReset(Adapter))
        DPRINT1("STMAC: DMA did not leave reset\n");
}

static VOID
StmacFreeDatapath(
    _In_ PSTMAC_ADAPTER Adapter)
{
    ULONG Index;

    if (Adapter->RxSlots != NULL)
    {
        for (Index = 0; Index < Adapter->RxCount; Index++)
        {
            ASSERT(!Adapter->RxSlots[Index].Indicated);
            if (Adapter->RxSlots[Index].NetBufferList != NULL)
                NdisFreeNetBufferList(Adapter->RxSlots[Index].NetBufferList);
            if (Adapter->RxSlots[Index].Mdl != NULL)
                NdisFreeMdl(Adapter->RxSlots[Index].Mdl);
        }
        ExFreePoolWithTag(Adapter->RxSlots, STMAC_TAG);
        Adapter->RxSlots = NULL;
    }
    if (Adapter->TxSlots != NULL)
    {
        ExFreePoolWithTag(Adapter->TxSlots, STMAC_TAG);
        Adapter->TxSlots = NULL;
    }
    if (Adapter->RxNblPool != NULL)
    {
        NdisFreeNetBufferListPool(Adapter->RxNblPool);
        Adapter->RxNblPool = NULL;
    }
    if (Adapter->Blocks != NULL)
    {
        for (Index = 0; Index < Adapter->BlockCount; Index++)
        {
            if (Adapter->Blocks[Index].VirtualAddress != NULL)
            {
                NdisMFreeSharedMemory(Adapter->MiniportHandle, STMAC_BLOCK_SIZE, TRUE,
                                      Adapter->Blocks[Index].VirtualAddress,
                                      Adapter->Blocks[Index].PhysicalAddress);
            }
        }
        ExFreePoolWithTag(Adapter->Blocks, STMAC_TAG);
        Adapter->Blocks = NULL;
    }
    if (Adapter->RxRing != NULL)
    {
        NdisMFreeSharedMemory(Adapter->MiniportHandle, Adapter->RxCount * sizeof(STMAC_DESCRIPTOR), FALSE,
                              (PVOID)Adapter->RxRing, Adapter->RxRingPhysical);
        Adapter->RxRing = NULL;
    }
    if (Adapter->TxRing != NULL)
    {
        NdisMFreeSharedMemory(Adapter->MiniportHandle, Adapter->TxCount * sizeof(STMAC_DESCRIPTOR), FALSE,
                              (PVOID)Adapter->TxRing, Adapter->TxRingPhysical);
        Adapter->TxRing = NULL;
    }
}

static PVOID
StmacAllocateShared(
    _In_ PSTMAC_ADAPTER Adapter,
    _In_ ULONG Length,
    _In_ BOOLEAN Cached,
    _Out_ PNDIS_PHYSICAL_ADDRESS Physical)
{
    PVOID Virtual = NULL;

    Physical->QuadPart = 0;
    NdisMAllocateSharedMemory(Adapter->MiniportHandle, Length, Cached, &Virtual, Physical);
    if (Virtual == NULL)
        return NULL;
    if ((ULONGLONG)Physical->QuadPart + Length > 0x100000000ULL)
    {
        NdisMFreeSharedMemory(Adapter->MiniportHandle, Length, Cached, Virtual, *Physical);
        Physical->QuadPart = 0;
        return NULL;
    }
    RtlZeroMemory(Virtual, Length);
    return Virtual;
}

static VOID
StmacBufferAddress(
    _In_ PSTMAC_ADAPTER Adapter,
    _In_ ULONG Buffer,
    _Out_ PUCHAR *Virtual,
    _Out_ PULONG Physical)
{
    PSTMAC_BLOCK Block = &Adapter->Blocks[Buffer / STMAC_BUFFERS_PER_BLOCK];
    ULONG Offset = (Buffer % STMAC_BUFFERS_PER_BLOCK) * STMAC_BUFFER_STRIDE;

    ASSERT(Buffer / STMAC_BUFFERS_PER_BLOCK < Adapter->BlockCount);
    *Virtual = (PUCHAR)Block->VirtualAddress + Offset;
    *Physical = Block->PhysicalAddress.LowPart + Offset;
}

static NDIS_STATUS
StmacAllocateDatapath(
    _In_ PSTMAC_ADAPTER Adapter)
{
    NET_BUFFER_LIST_POOL_PARAMETERS PoolParameters;
    PNET_BUFFER_LIST Nbl;
    ULONG Buffers;
    ULONG Index;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Adapter->RxSlots = ExAllocatePoolWithTag(NonPagedPool, Adapter->RxCount * sizeof(STMAC_RX_SLOT), STMAC_TAG);
    Adapter->TxSlots = ExAllocatePoolWithTag(NonPagedPool, Adapter->TxCount * sizeof(STMAC_TX_SLOT), STMAC_TAG);
    Buffers = Adapter->RxCount + Adapter->TxCount;
    Adapter->BlockCount = (Buffers + STMAC_BUFFERS_PER_BLOCK - 1) / STMAC_BUFFERS_PER_BLOCK;
    Adapter->Blocks = ExAllocatePoolWithTag(NonPagedPool, Adapter->BlockCount * sizeof(STMAC_BLOCK), STMAC_TAG);
    if (Adapter->RxSlots == NULL || Adapter->TxSlots == NULL || Adapter->Blocks == NULL)
        return NDIS_STATUS_RESOURCES;
    RtlZeroMemory(Adapter->RxSlots, Adapter->RxCount * sizeof(STMAC_RX_SLOT));
    RtlZeroMemory(Adapter->TxSlots, Adapter->TxCount * sizeof(STMAC_TX_SLOT));
    RtlZeroMemory(Adapter->Blocks, Adapter->BlockCount * sizeof(STMAC_BLOCK));

    Adapter->RxRing = StmacAllocateShared(Adapter, Adapter->RxCount * sizeof(STMAC_DESCRIPTOR), FALSE,
                                          &Adapter->RxRingPhysical);
    Adapter->TxRing = StmacAllocateShared(Adapter, Adapter->TxCount * sizeof(STMAC_DESCRIPTOR), FALSE,
                                          &Adapter->TxRingPhysical);
    if (Adapter->RxRing == NULL || Adapter->TxRing == NULL)
        return NDIS_STATUS_RESOURCES;

    for (Index = 0; Index < Adapter->BlockCount; Index++)
    {
        Adapter->Blocks[Index].VirtualAddress =
            StmacAllocateShared(Adapter, STMAC_BLOCK_SIZE, TRUE, &Adapter->Blocks[Index].PhysicalAddress);
        if (Adapter->Blocks[Index].VirtualAddress == NULL)
            return NDIS_STATUS_RESOURCES;
    }

    RtlZeroMemory(&PoolParameters, sizeof(PoolParameters));
    PoolParameters.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    PoolParameters.Header.Revision = NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    PoolParameters.Header.Size = NDIS_SIZEOF_NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    PoolParameters.ProtocolId = NDIS_PROTOCOL_ID_DEFAULT;
    PoolParameters.fAllocateNetBuffer = TRUE;
    PoolParameters.PoolTag = STMAC_TAG;
    Adapter->RxNblPool = NdisAllocateNetBufferListPool(Adapter->MiniportHandle, &PoolParameters);
    if (Adapter->RxNblPool == NULL)
        return NDIS_STATUS_RESOURCES;

    for (Index = 0; Index < Adapter->RxCount; Index++)
    {
        PSTMAC_RX_SLOT Slot = &Adapter->RxSlots[Index];

        StmacBufferAddress(Adapter, Index, &Slot->VirtualAddress, &Slot->PhysicalAddress);
        Slot->Mdl = NdisAllocateMdl(Adapter->MiniportHandle, Slot->VirtualAddress, STMAC_BUFFER_SIZE);
        if (Slot->Mdl == NULL)
            return NDIS_STATUS_RESOURCES;
        Nbl = NdisAllocateNetBufferAndNetBufferList(Adapter->RxNblPool, 0, 0, Slot->Mdl, 0, STMAC_BUFFER_SIZE);
        if (Nbl == NULL)
            return NDIS_STATUS_RESOURCES;
        Nbl->SourceHandle = Adapter->MiniportHandle;
        NET_BUFFER_LIST_MINIPORT_RESERVED(Nbl)[0] = (PVOID)(ULONG_PTR)Index;
        Slot->NetBufferList = Nbl;
    }

    for (Index = 0; Index < Adapter->TxCount; Index++)
    {
        StmacBufferAddress(Adapter, Adapter->RxCount + Index,
                           &Adapter->TxSlots[Index].VirtualAddress,
                           &Adapter->TxSlots[Index].PhysicalAddress);
    }
    return NDIS_STATUS_SUCCESS;
}

static VOID
StmacReleaseReceives(
    _In_ PSTMAC_ADAPTER Adapter,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ BOOLEAN AtDispatch)
{
    PNET_BUFFER_LIST Nbl;
    PNET_BUFFER_LIST Next;
    BOOLEAN PauseDone = FALSE;
    BOOLEAN Armed = FALSE;
    ULONG Index;

    if (AtDispatch)
        NdisDprAcquireSpinLock(&Adapter->RxLock);
    else
        NdisAcquireSpinLock(&Adapter->RxLock);

    for (Nbl = NetBufferLists; Nbl != NULL; Nbl = Next)
    {
        Next = NET_BUFFER_LIST_NEXT_NBL(Nbl);
        NET_BUFFER_LIST_NEXT_NBL(Nbl) = NULL;
        Index = (ULONG)(ULONG_PTR)NET_BUFFER_LIST_MINIPORT_RESERVED(Nbl)[0];

        ASSERT(Index < Adapter->RxCount);
        ASSERT(Adapter->RxSlots[Index].NetBufferList == Nbl);
        ASSERT(Adapter->RxSlots[Index].Indicated);
        ASSERT(Adapter->RxOutstanding != 0);

        Adapter->RxSlots[Index].Indicated = FALSE;
        Adapter->RxOutstanding--;
        StmacArmRxSlot(Adapter, Index);
        Armed = TRUE;
    }

    if (Adapter->State == StmacStatePausing && Adapter->RxOutstanding == 0)
    {
        Adapter->State = StmacStatePaused;
        PauseDone = TRUE;
    }

    if (AtDispatch)
        NdisDprReleaseSpinLock(&Adapter->RxLock);
    else
        NdisReleaseSpinLock(&Adapter->RxLock);

    if (Armed)
        StmacWrite(Adapter, STMAC_DMA_RX_POLL_DEMAND, 1);
    if (PauseDone)
        NdisMPauseComplete(Adapter->MiniportHandle);
}

static VOID
StmacReceive(
    _In_ PSTMAC_ADAPTER Adapter)
{
    PNET_BUFFER_LIST Head = NULL;
    PNET_BUFFER_LIST Tail = NULL;
    PSTMAC_RX_SLOT Slot;
    PNET_BUFFER Nb;
    BOOLEAN Armed = FALSE;
    BOOLEAN Resources;
    ULONG Indicated = 0;
    ULONG Budget;
    ULONG Status;
    ULONG Length;
    ULONG Flags;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    NdisDprAcquireSpinLock(&Adapter->RxLock);
    for (Budget = Adapter->RxCount; Budget != 0; Budget--)
    {
        Slot = &Adapter->RxSlots[Adapter->RxNext];
        if (Slot->Indicated)
            break;
        Status = Adapter->RxRing[Adapter->RxNext].Status;
        if (Status & STMAC_DESC_OWN)
            break;
        KeMemoryBarrier();

        if (!StmacRxFrameGood(Status))
        {
            Adapter->RxErrors++;
            StmacArmRxSlot(Adapter, Adapter->RxNext);
            Armed = TRUE;
        }
        else if (Adapter->State != StmacStateRunning || Adapter->PacketFilter == 0)
        {
            StmacArmRxSlot(Adapter, Adapter->RxNext);
            Armed = TRUE;
        }
        else
        {
            Length = StmacRxFrameLength(Status);
            Nb = NET_BUFFER_LIST_FIRST_NB(Slot->NetBufferList);
            NET_BUFFER_DATA_OFFSET(Nb) = 0;
            NET_BUFFER_CURRENT_MDL(Nb) = Slot->Mdl;
            NET_BUFFER_CURRENT_MDL_OFFSET(Nb) = 0;
            NET_BUFFER_DATA_LENGTH(Nb) = Length;
            NET_BUFFER_LIST_STATUS(Slot->NetBufferList) = NDIS_STATUS_SUCCESS;
            NET_BUFFER_LIST_NEXT_NBL(Slot->NetBufferList) = NULL;
            if (Tail == NULL)
                Head = Slot->NetBufferList;
            else
                NET_BUFFER_LIST_NEXT_NBL(Tail) = Slot->NetBufferList;
            Tail = Slot->NetBufferList;
            Slot->Indicated = TRUE;
            Adapter->RxOutstanding++;
            Adapter->RxPackets++;
            Adapter->RxBytes += Length;
            Indicated++;
        }
        Adapter->RxNext = (Adapter->RxNext + 1) % Adapter->RxCount;
    }
    Resources = Indicated != 0 && Adapter->RxCount - Adapter->RxOutstanding < Adapter->RxCount / 8;
    NdisDprReleaseSpinLock(&Adapter->RxLock);

    if (Armed)
        StmacWrite(Adapter, STMAC_DMA_RX_POLL_DEMAND, 1);
    if (Indicated == 0)
        return;

    Flags = NDIS_RECEIVE_FLAGS_DISPATCH_LEVEL | (Resources ? NDIS_RECEIVE_FLAGS_RESOURCES : 0);
    NdisMIndicateReceiveNetBufferLists(Adapter->MiniportHandle, Head, NDIS_DEFAULT_PORT_NUMBER, Indicated, Flags);
    if (Resources)
        StmacReleaseReceives(Adapter, Head, TRUE);
}

static ULONG
StmacNetBufferCount(
    _In_ PNET_BUFFER_LIST Nbl)
{
    PNET_BUFFER Nb;
    ULONG Count = 0;

    for (Nb = NET_BUFFER_LIST_FIRST_NB(Nbl); Nb != NULL; Nb = NET_BUFFER_NEXT_NB(Nb))
        Count++;
    return Count;
}

static NDIS_STATUS
StmacValidateNbl(
    _In_ PSTMAC_ADAPTER Adapter,
    _In_ PNET_BUFFER_LIST Nbl)
{
    PNET_BUFFER Nb;
    ULONG Count = 0;

    for (Nb = NET_BUFFER_LIST_FIRST_NB(Nbl); Nb != NULL; Nb = NET_BUFFER_NEXT_NB(Nb))
    {
        if (NET_BUFFER_DATA_LENGTH(Nb) < STMAC_ETH_HEADER_LENGTH ||
            NET_BUFFER_DATA_LENGTH(Nb) > STMAC_MAX_FRAME)
        {
            return NDIS_STATUS_INVALID_LENGTH;
        }
        Count++;
    }
    if (Count == 0 || Count > Adapter->TxCount)
        return NDIS_STATUS_INVALID_PACKET;
    return NDIS_STATUS_SUCCESS;
}

static VOID
StmacPostNetBuffer(
    _In_ PSTMAC_ADAPTER Adapter,
    _In_ PNET_BUFFER Nb)
{
    PSTMAC_TX_SLOT Slot = &Adapter->TxSlots[Adapter->TxHead];
    PSTMAC_DESCRIPTOR Descriptor = &Adapter->TxRing[Adapter->TxHead];
    ULONG Length = NET_BUFFER_DATA_LENGTH(Nb);
    PVOID Data;

    ASSERT(Adapter->TxFree != 0);
    ASSERT(!(Descriptor->Status & STMAC_DESC_OWN));
    ASSERT(Length >= STMAC_ETH_HEADER_LENGTH && Length <= STMAC_MAX_FRAME);

    Data = NdisGetDataBuffer(Nb, Length, Slot->VirtualAddress, 1, 0);
    ASSERT(Data != NULL);
    if (Data != NULL && Data != Slot->VirtualAddress)
        RtlCopyMemory(Slot->VirtualAddress, Data, Length);
    Slot->Length = Length;

    Descriptor->Buffer1 = Slot->PhysicalAddress;
    Descriptor->Buffer2 = 0;
    Descriptor->Control = Length & STMAC_TDES1_SIZE_MASK;
    KeMemoryBarrier();
    Descriptor->Status = StmacTxDescriptorStatus(Adapter->TxHead == Adapter->TxCount - 1);

    Adapter->TxHead = (Adapter->TxHead + 1) % Adapter->TxCount;
    Adapter->TxFree--;
}

static BOOLEAN
StmacDrainSendQueue(
    _In_ PSTMAC_ADAPTER Adapter,
    _Inout_ PNET_BUFFER_LIST *CompleteHead,
    _Inout_ PNET_BUFFER_LIST *CompleteTail)
{
    PNET_BUFFER_LIST Nbl;
    PNET_BUFFER Nb;
    BOOLEAN Posted = FALSE;

    while ((Nbl = Adapter->TxQueueHead) != NULL)
    {
        if (StmacNetBufferCount(Nbl) > Adapter->TxFree)
            break;

        Adapter->TxQueueHead = NET_BUFFER_LIST_NEXT_NBL(Nbl);
        if (Adapter->TxQueueHead == NULL)
            Adapter->TxQueueTail = NULL;
        NET_BUFFER_LIST_NEXT_NBL(Nbl) = NULL;

        for (Nb = NET_BUFFER_LIST_FIRST_NB(Nbl); Nb != NULL; Nb = NET_BUFFER_NEXT_NB(Nb))
            StmacPostNetBuffer(Adapter, Nb);
        Posted = TRUE;

        NET_BUFFER_LIST_STATUS(Nbl) = NDIS_STATUS_SUCCESS;
        if (*CompleteTail == NULL)
            *CompleteHead = Nbl;
        else
            NET_BUFFER_LIST_NEXT_NBL(*CompleteTail) = Nbl;
        *CompleteTail = Nbl;
    }
    return Posted;
}

static VOID
StmacTransmitComplete(
    _In_ PSTMAC_ADAPTER Adapter)
{
    PNET_BUFFER_LIST CompleteHead = NULL;
    PNET_BUFFER_LIST CompleteTail = NULL;
    BOOLEAN Posted;
    ULONG Status;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    NdisDprAcquireSpinLock(&Adapter->TxLock);
    while (Adapter->TxFree < Adapter->TxCount)
    {
        Status = Adapter->TxRing[Adapter->TxTail].Status;
        if (Status & STMAC_DESC_OWN)
            break;
        KeMemoryBarrier();
        if (Status & STMAC_TDES0_ERROR_SUMMARY)
        {
            Adapter->TxErrors++;
        }
        else
        {
            Adapter->TxPackets++;
            Adapter->TxBytes += Adapter->TxSlots[Adapter->TxTail].Length;
        }
        Adapter->TxTail = (Adapter->TxTail + 1) % Adapter->TxCount;
        Adapter->TxFree++;
    }
    Posted = StmacDrainSendQueue(Adapter, &CompleteHead, &CompleteTail);
    NdisDprReleaseSpinLock(&Adapter->TxLock);

    if (Posted)
        StmacWrite(Adapter, STMAC_DMA_TX_POLL_DEMAND, 1);
    if (CompleteHead != NULL)
        NdisMSendNetBufferListsComplete(Adapter->MiniportHandle, CompleteHead,
                                        NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL);
}

static BOOLEAN
NTAPI
StmacInterrupt(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _Out_ PBOOLEAN QueueDefaultInterruptDpc,
    _Out_ PULONG TargetProcessors)
{
    PSTMAC_ADAPTER Adapter = MiniportInterruptContext;
    ULONG Status;

    *QueueDefaultInterruptDpc = FALSE;
    *TargetProcessors = 0;

    if (StmacRead(Adapter, STMAC_DMA_INTERRUPT_ENABLE) == 0)
        return FALSE;
    Status = StmacRead(Adapter, STMAC_DMA_STATUS);
    if (!(Status & (STMAC_DMA_STATUS_NIS | STMAC_DMA_STATUS_AIS)))
        return FALSE;

    StmacWrite(Adapter, STMAC_DMA_INTERRUPT_ENABLE, 0);
    *QueueDefaultInterruptDpc = TRUE;
    return TRUE;
}

static VOID
NTAPI
StmacInterruptDpc(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _In_ PVOID MiniportDpcContext,
    _In_ PVOID ReceiveThrottleParameters,
    _In_ PVOID NdisReserved2)
{
    PSTMAC_ADAPTER Adapter = MiniportInterruptContext;
    ULONG Status;

    UNREFERENCED_PARAMETER(MiniportDpcContext);
    UNREFERENCED_PARAMETER(ReceiveThrottleParameters);
    UNREFERENCED_PARAMETER(NdisReserved2);

    Status = StmacRead(Adapter, STMAC_DMA_STATUS) & STMAC_DMA_STATUS_CLEARABLE;
    StmacWrite(Adapter, STMAC_DMA_STATUS, Status);

    if (Status & STMAC_DMA_STATUS_FBI)
    {
        DPRINT1("STMAC: fatal bus error, DMA status %08lx\n", Status);
        Adapter->HardwareFailed = TRUE;
        return;
    }
    if (Status & STMAC_DMA_STATUS_RU)
        Adapter->RxNoBuffer++;

    StmacReceive(Adapter);
    StmacTransmitComplete(Adapter);
    StmacWrite(Adapter, STMAC_DMA_INTERRUPT_ENABLE, STMAC_DMA_INTERRUPTS);
}

static VOID
NTAPI
StmacEnableInterrupt(
    _In_ NDIS_HANDLE MiniportInterruptContext)
{
    PSTMAC_ADAPTER Adapter = MiniportInterruptContext;

    if (!Adapter->HardwareFailed)
        StmacWrite(Adapter, STMAC_DMA_INTERRUPT_ENABLE, STMAC_DMA_INTERRUPTS);
}

static VOID
NTAPI
StmacDisableInterrupt(
    _In_ NDIS_HANDLE MiniportInterruptContext)
{
    StmacWrite((PSTMAC_ADAPTER)MiniportInterruptContext, STMAC_DMA_INTERRUPT_ENABLE, 0);
}

static VOID
NTAPI
StmacProcessSgList(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID Reserved,
    _In_ PSCATTER_GATHER_LIST ScatterGatherList,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Reserved);
    UNREFERENCED_PARAMETER(ScatterGatherList);
    UNREFERENCED_PARAMETER(Context);
    ASSERT(FALSE);
}

static ULONG
StmacReadInteger(
    _In_ NDIS_HANDLE Configuration,
    _In_ PCWSTR Name,
    _In_ ULONG Default,
    _In_ ULONG Minimum,
    _In_ ULONG Maximum)
{
    PNDIS_CONFIGURATION_PARAMETER Parameter;
    NDIS_STRING Keyword;
    NDIS_STATUS Status;

    NdisInitUnicodeString(&Keyword, Name);
    NdisReadConfiguration(&Status, &Parameter, Configuration, &Keyword, NdisParameterInteger);
    if (Status != NDIS_STATUS_SUCCESS ||
        Parameter->ParameterData.IntegerData < Minimum ||
        Parameter->ParameterData.IntegerData > Maximum)
    {
        return Default;
    }
    return Parameter->ParameterData.IntegerData;
}

static VOID
StmacReadConfiguration(
    _In_ PSTMAC_ADAPTER Adapter)
{
    NDIS_CONFIGURATION_OBJECT ConfigurationObject;
    NDIS_HANDLE Configuration;
    PUCHAR NetworkAddress;
    UINT NetworkAddressLength;
    NDIS_STATUS Status;

    Adapter->SpeedDuplex = StmacSpeedDuplexAuto;
    Adapter->RxCount = STMAC_RX_DEFAULT;
    Adapter->TxCount = STMAC_TX_DEFAULT;

    RtlZeroMemory(&ConfigurationObject, sizeof(ConfigurationObject));
    ConfigurationObject.Header.Type = NDIS_OBJECT_TYPE_CONFIGURATION_OBJECT;
    ConfigurationObject.Header.Revision = NDIS_CONFIGURATION_OBJECT_REVISION_1;
    ConfigurationObject.Header.Size = NDIS_SIZEOF_CONFIGURATION_OBJECT_REVISION_1;
    ConfigurationObject.NdisHandle = Adapter->MiniportHandle;
    if (NdisOpenConfigurationEx(&ConfigurationObject, &Configuration) != NDIS_STATUS_SUCCESS)
        return;

    Adapter->SpeedDuplex = (STMAC_SPEED_DUPLEX)StmacReadInteger(Configuration, L"*SpeedDuplex",
                                                                StmacSpeedDuplexAuto, StmacSpeedDuplexAuto,
                                                                StmacSpeedDuplexCount - 1);
    Adapter->RxCount = StmacReadInteger(Configuration, L"*ReceiveBuffers", STMAC_RX_DEFAULT,
                                        STMAC_RING_MIN, STMAC_RING_MAX);
    Adapter->TxCount = StmacReadInteger(Configuration, L"*TransmitBuffers", STMAC_TX_DEFAULT,
                                        STMAC_RING_MIN, STMAC_RING_MAX);

    NdisReadNetworkAddress(&Status, (PVOID *)&NetworkAddress, &NetworkAddressLength, Configuration);
    if (Status == NDIS_STATUS_SUCCESS &&
        NetworkAddressLength == STMAC_ETH_ADDRESS_LENGTH &&
        StmacAddressUsable(NetworkAddress))
    {
        RtlCopyMemory(Adapter->CurrentAddress, NetworkAddress, STMAC_ETH_ADDRESS_LENGTH);
    }
    NdisCloseConfiguration(Configuration);
}

static VOID
StmacReadPermanentAddress(
    _In_ PSTMAC_ADAPTER Adapter)
{
    LARGE_INTEGER Counter;
    ULONG Seed;
    ULONG Random;

    StmacAddressFromRegisters(StmacRead(Adapter, STMAC_MAC_ADDRESS0_HIGH),
                              StmacRead(Adapter, STMAC_MAC_ADDRESS0_LOW),
                              Adapter->PermanentAddress);
    if (StmacAddressUsable(Adapter->PermanentAddress))
        return;

    /* FIXME: firmware left no station address in MAC Address0; a random locally administered one is used */
    Counter = KeQueryPerformanceCounter(NULL);
    Seed = Counter.LowPart ^ (ULONG)(ULONG_PTR)Adapter;
    Random = RtlRandomEx(&Seed);
    Adapter->PermanentAddress[0] = 0x02;
    Adapter->PermanentAddress[1] = (UCHAR)Random;
    Adapter->PermanentAddress[2] = (UCHAR)(Random >> 8);
    Random = RtlRandomEx(&Seed);
    Adapter->PermanentAddress[3] = (UCHAR)Random;
    Adapter->PermanentAddress[4] = (UCHAR)(Random >> 8);
    Adapter->PermanentAddress[5] = (UCHAR)(Random >> 16);
    ASSERT(StmacAddressUsable(Adapter->PermanentAddress));
}

static NDIS_STATUS
StmacMapRegisters(
    _In_ PSTMAC_ADAPTER Adapter,
    _In_ PNDIS_RESOURCE_LIST Resources)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    NDIS_STATUS Status;
    ULONG Index;

    if (Resources == NULL)
        return NDIS_STATUS_RESOURCE_CONFLICT;

    for (Index = 0; Index < Resources->Count; Index++)
    {
        Descriptor = &Resources->PartialDescriptors[Index];
        if (Descriptor->Type != CmResourceTypeMemory || Descriptor->u.Memory.Length < STMAC_REGISTER_SPAN)
            continue;

        Status = NdisMMapIoSpace((PVOID *)&Adapter->Registers, Adapter->MiniportHandle,
                                 Descriptor->u.Memory.Start, Descriptor->u.Memory.Length);
        if (Status != NDIS_STATUS_SUCCESS)
            return Status;
        Adapter->RegisterPhysical = Descriptor->u.Memory.Start;
        Adapter->RegisterLength = Descriptor->u.Memory.Length;
        return NDIS_STATUS_SUCCESS;
    }
    return NDIS_STATUS_RESOURCE_CONFLICT;
}

static VOID
StmacEnableBusMaster(
    _In_ PSTMAC_ADAPTER Adapter)
{
    USHORT Command = 0;

    if (NdisMGetBusData(Adapter->MiniportHandle, PCI_WHICHSPACE_CONFIG, STMAC_PCI_COMMAND,
                        &Command, sizeof(Command)) != sizeof(Command))
    {
        return;
    }
    if (Command & STMAC_PCI_BUS_MASTER)
        return;
    Command |= STMAC_PCI_BUS_MASTER;
    NdisMSetBusData(Adapter->MiniportHandle, PCI_WHICHSPACE_CONFIG, STMAC_PCI_COMMAND,
                    &Command, sizeof(Command));
}

static NDIS_STATUS
StmacSetRegistrationAttributes(
    _In_ PSTMAC_ADAPTER Adapter)
{
    NDIS_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES Attributes;

    RtlZeroMemory(&Attributes, sizeof(Attributes));
    Attributes.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES;
    Attributes.Header.Revision = NDIS_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES_REVISION_1;
    Attributes.Header.Size = NDIS_SIZEOF_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES_REVISION_1;
    Attributes.MiniportAdapterContext = Adapter;
    Attributes.AttributeFlags = NDIS_MINIPORT_ATTRIBUTES_HARDWARE_DEVICE | NDIS_MINIPORT_ATTRIBUTES_BUS_MASTER;
    Attributes.CheckForHangTimeInSeconds = 4;
    Attributes.InterfaceType = NdisInterfacePci;
    return NdisMSetMiniportAttributes(Adapter->MiniportHandle, (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&Attributes);
}

static NDIS_STATUS
StmacSetGeneralAttributes(
    _In_ PSTMAC_ADAPTER Adapter)
{
    NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES Attributes;
    NDIS_LINK_STATE LinkState;

    StmacFillLinkState(Adapter, &LinkState);
    RtlZeroMemory(&Attributes, sizeof(Attributes));
    Attributes.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES;
    Attributes.Header.Revision = NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_1;
    Attributes.Header.Size = NDIS_SIZEOF_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_1;
    Attributes.MediaType = NdisMedium802_3;
    Attributes.PhysicalMediumType = NdisPhysicalMedium802_3;
    Attributes.MtuSize = STMAC_MTU;
    Attributes.MaxXmitLinkSpeed = STMAC_LINK_SPEED_100M;
    Attributes.MaxRcvLinkSpeed = STMAC_LINK_SPEED_100M;
    Attributes.XmitLinkSpeed = LinkState.XmitLinkSpeed;
    Attributes.RcvLinkSpeed = LinkState.RcvLinkSpeed;
    Attributes.MediaConnectState = LinkState.MediaConnectState;
    Attributes.MediaDuplexState = LinkState.MediaDuplexState;
    Attributes.LookaheadSize = Adapter->Lookahead;
    Attributes.MacOptions = STMAC_MAC_OPTIONS;
    Attributes.SupportedPacketFilters = STMAC_SUPPORTED_FILTERS;
    Attributes.MaxMulticastListSize = STMAC_MAX_MULTICAST;
    Attributes.MacAddressLength = STMAC_ETH_ADDRESS_LENGTH;
    RtlCopyMemory(Attributes.PermanentMacAddress, Adapter->PermanentAddress, STMAC_ETH_ADDRESS_LENGTH);
    RtlCopyMemory(Attributes.CurrentMacAddress, Adapter->CurrentAddress, STMAC_ETH_ADDRESS_LENGTH);
    Attributes.RecvScaleCapabilities = NULL;
    Attributes.AccessType = NET_IF_ACCESS_BROADCAST;
    Attributes.DirectionType = NET_IF_DIRECTION_SENDRECEIVE;
    Attributes.ConnectionType = NET_IF_CONNECTION_DEDICATED;
    Attributes.IfType = IF_TYPE_ETHERNET_CSMACD;
    Attributes.IfConnectorPresent = TRUE;
    Attributes.SupportedPauseFunctions = NdisPauseFunctionsUnsupported;
    Attributes.SupportedOidList = (PNDIS_OID)StmacSupportedOids;
    Attributes.SupportedOidListLength = sizeof(StmacSupportedOids);
    Attributes.SupportedStatistics = NDIS_STATISTICS_XMIT_OK_SUPPORTED |
                                     NDIS_STATISTICS_RCV_OK_SUPPORTED |
                                     NDIS_STATISTICS_XMIT_ERROR_SUPPORTED |
                                     NDIS_STATISTICS_RCV_ERROR_SUPPORTED |
                                     NDIS_STATISTICS_RCV_NO_BUFFER_SUPPORTED;
    return NdisMSetMiniportAttributes(Adapter->MiniportHandle, (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&Attributes);
}

static NDIS_STATUS
StmacRegisterInterrupt(
    _In_ PSTMAC_ADAPTER Adapter)
{
    NDIS_MINIPORT_INTERRUPT_CHARACTERISTICS Characteristics;

    RtlZeroMemory(&Characteristics, sizeof(Characteristics));
    Characteristics.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_INTERRUPT;
    Characteristics.Header.Revision = NDIS_MINIPORT_INTERRUPT_REVISION_1;
    Characteristics.Header.Size = NDIS_SIZEOF_MINIPORT_INTERRUPT_CHARACTERISTICS_REVISION_1;
    Characteristics.InterruptHandler = StmacInterrupt;
    Characteristics.InterruptDpcHandler = StmacInterruptDpc;
    Characteristics.DisableInterruptHandler = StmacDisableInterrupt;
    Characteristics.EnableInterruptHandler = StmacEnableInterrupt;
    return NdisMRegisterInterruptEx(Adapter->MiniportHandle, Adapter, &Characteristics, &Adapter->InterruptHandle);
}

static NDIS_STATUS
StmacRegisterDma(
    _In_ PSTMAC_ADAPTER Adapter)
{
    NDIS_SG_DMA_DESCRIPTION Description;

    RtlZeroMemory(&Description, sizeof(Description));
    Description.Header.Type = NDIS_OBJECT_TYPE_SG_DMA_DESCRIPTION;
    Description.Header.Revision = NDIS_SG_DMA_DESCRIPTION_REVISION_1;
    Description.Header.Size = NDIS_SIZEOF_SG_DMA_DESCRIPTION_REVISION_1;
    Description.MaximumPhysicalMapping = STMAC_BUFFER_SIZE;
    Description.ProcessSGListHandler = StmacProcessSgList;
    return NdisMRegisterScatterGatherDma(Adapter->MiniportHandle, &Description, &Adapter->DmaHandle);
}

static NDIS_STATUS
StmacStartLinkTimer(
    _In_ PSTMAC_ADAPTER Adapter)
{
    NDIS_TIMER_CHARACTERISTICS Characteristics;
    LARGE_INTEGER DueTime;
    NDIS_STATUS Status;

    RtlZeroMemory(&Characteristics, sizeof(Characteristics));
    Characteristics.Header.Type = NDIS_OBJECT_TYPE_TIMER_CHARACTERISTICS;
    Characteristics.Header.Revision = NDIS_TIMER_CHARACTERISTICS_REVISION_1;
    Characteristics.Header.Size = NDIS_SIZEOF_TIMER_CHARACTERISTICS_REVISION_1;
    Characteristics.AllocationTag = STMAC_TAG;
    Characteristics.TimerFunction = StmacLinkTimer;
    Characteristics.FunctionContext = Adapter;
    Status = NdisAllocateTimerObject(Adapter->MiniportHandle, &Characteristics, &Adapter->LinkTimer);
    if (Status != NDIS_STATUS_SUCCESS)
        return Status;

    DueTime.QuadPart = -10000LL * STMAC_LINK_POLL_MS;
    NdisSetTimerObject(Adapter->LinkTimer, DueTime, STMAC_LINK_POLL_MS, Adapter);
    return NDIS_STATUS_SUCCESS;
}

static VOID
StmacFreeAdapter(
    _In_ PSTMAC_ADAPTER Adapter)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Adapter->LinkTimer != NULL)
    {
        NdisCancelTimerObject(Adapter->LinkTimer);
        KeFlushQueuedDpcs();
        NdisFreeTimerObject(Adapter->LinkTimer);
        Adapter->LinkTimer = NULL;
    }
    if (Adapter->Registers != NULL)
        StmacWrite(Adapter, STMAC_DMA_INTERRUPT_ENABLE, 0);
    if (Adapter->InterruptHandle != NULL)
    {
        NdisMDeregisterInterruptEx(Adapter->InterruptHandle);
        Adapter->InterruptHandle = NULL;
    }
    StmacStopHardware(Adapter);
    ASSERT(Adapter->TxQueueHead == NULL);
    ASSERT(Adapter->RxOutstanding == 0);
    StmacFreeDatapath(Adapter);
    if (Adapter->DmaHandle != NULL)
    {
        NdisMDeregisterScatterGatherDma(Adapter->DmaHandle);
        Adapter->DmaHandle = NULL;
    }
    if (Adapter->Registers != NULL)
    {
        NdisMUnmapIoSpace(Adapter->MiniportHandle, Adapter->Registers, Adapter->RegisterLength);
        Adapter->Registers = NULL;
    }
    NdisFreeSpinLock(&Adapter->TxLock);
    NdisFreeSpinLock(&Adapter->RxLock);
    ExFreePoolWithTag(Adapter, STMAC_TAG);
}

static NDIS_STATUS
NTAPI
StmacInitializeEx(
    _In_ NDIS_HANDLE MiniportAdapterHandle,
    _In_ NDIS_HANDLE MiniportDriverContext,
    _In_ PNDIS_MINIPORT_INIT_PARAMETERS MiniportInitParameters)
{
    PSTMAC_ADAPTER Adapter;
    NDIS_STATUS Status;

    UNREFERENCED_PARAMETER(MiniportDriverContext);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Adapter = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Adapter), STMAC_TAG);
    if (Adapter == NULL)
        return NDIS_STATUS_RESOURCES;
    RtlZeroMemory(Adapter, sizeof(*Adapter));
    Adapter->MiniportHandle = MiniportAdapterHandle;
    Adapter->State = StmacStatePaused;
    Adapter->Lookahead = STMAC_MTU;
    NdisAllocateSpinLock(&Adapter->RxLock);
    NdisAllocateSpinLock(&Adapter->TxLock);

    Status = StmacSetRegistrationAttributes(Adapter);
    if (Status != NDIS_STATUS_SUCCESS)
        goto Failure;
    Status = StmacMapRegisters(Adapter, (PNDIS_RESOURCE_LIST)MiniportInitParameters->AllocatedResources);
    if (Status != NDIS_STATUS_SUCCESS)
        goto Failure;
    StmacEnableBusMaster(Adapter);

    StmacReadPermanentAddress(Adapter);
    RtlCopyMemory(Adapter->CurrentAddress, Adapter->PermanentAddress, STMAC_ETH_ADDRESS_LENGTH);
    StmacReadConfiguration(Adapter);

    Status = StmacRegisterDma(Adapter);
    if (Status != NDIS_STATUS_SUCCESS)
        goto Failure;
    Status = StmacAllocateDatapath(Adapter);
    if (Status != NDIS_STATUS_SUCCESS)
        goto Failure;

    if (!StmacSoftwareReset(Adapter))
    {
        Status = NDIS_STATUS_HARD_ERRORS;
        goto Failure;
    }
    Status = StmacProbePhy(Adapter);
    if (Status != NDIS_STATUS_SUCCESS)
        goto Failure;
    Status = StmacConfigurePhy(Adapter);
    if (Status != NDIS_STATUS_SUCCESS)
        goto Failure;

    Status = StmacStartHardware(Adapter);
    if (Status != NDIS_STATUS_SUCCESS)
        goto Failure;
    Status = StmacRegisterInterrupt(Adapter);
    if (Status != NDIS_STATUS_SUCCESS)
        goto Failure;
    Status = StmacSetGeneralAttributes(Adapter);
    if (Status != NDIS_STATUS_SUCCESS)
        goto Failure;
    Status = StmacStartLinkTimer(Adapter);
    if (Status != NDIS_STATUS_SUCCESS)
        goto Failure;

    StmacWrite(Adapter, STMAC_DMA_INTERRUPT_ENABLE, STMAC_DMA_INTERRUPTS);
    DPRINT1("STMAC: registers %I64x, PHY %lu id %08lx, %lu receive and %lu transmit buffers\n",
            Adapter->RegisterPhysical.QuadPart, Adapter->PhyAddress, Adapter->PhyId,
            Adapter->RxCount, Adapter->TxCount);
    return NDIS_STATUS_SUCCESS;

Failure:
    DPRINT1("STMAC: initialization failed with %08lx\n", Status);
    StmacFreeAdapter(Adapter);
    return Status;
}

static VOID
NTAPI
StmacHaltEx(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ NDIS_HALT_ACTION HaltAction)
{
    PSTMAC_ADAPTER Adapter = MiniportAdapterContext;

    UNREFERENCED_PARAMETER(HaltAction);
    ASSERT(Adapter->State == StmacStatePaused);
    StmacFreeAdapter(Adapter);
}

static VOID
StmacCompleteNbls(
    _In_ PSTMAC_ADAPTER Adapter,
    _In_opt_ PNET_BUFFER_LIST Nbls,
    _In_ NDIS_STATUS Status,
    _In_ ULONG CompleteFlags)
{
    PNET_BUFFER_LIST Nbl;

    if (Nbls == NULL)
        return;
    for (Nbl = Nbls; Nbl != NULL; Nbl = NET_BUFFER_LIST_NEXT_NBL(Nbl))
        NET_BUFFER_LIST_STATUS(Nbl) = Status;
    NdisMSendNetBufferListsComplete(Adapter->MiniportHandle, Nbls, CompleteFlags);
}

static NDIS_STATUS
NTAPI
StmacPause(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_MINIPORT_PAUSE_PARAMETERS PauseParameters)
{
    PSTMAC_ADAPTER Adapter = MiniportAdapterContext;
    PNET_BUFFER_LIST Queued;
    NDIS_STATUS Status;

    UNREFERENCED_PARAMETER(PauseParameters);

    NdisAcquireSpinLock(&Adapter->TxLock);
    NdisDprAcquireSpinLock(&Adapter->RxLock);
    ASSERT(Adapter->State == StmacStateRunning);
    if (Adapter->RxOutstanding == 0)
    {
        Adapter->State = StmacStatePaused;
        Status = NDIS_STATUS_SUCCESS;
    }
    else
    {
        Adapter->State = StmacStatePausing;
        Status = NDIS_STATUS_PENDING;
    }
    NdisDprReleaseSpinLock(&Adapter->RxLock);
    Queued = Adapter->TxQueueHead;
    Adapter->TxQueueHead = Adapter->TxQueueTail = NULL;
    NdisReleaseSpinLock(&Adapter->TxLock);

    StmacCompleteNbls(Adapter, Queued, NDIS_STATUS_PAUSED, 0);
    return Status;
}

static NDIS_STATUS
NTAPI
StmacRestart(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_MINIPORT_RESTART_PARAMETERS RestartParameters)
{
    PSTMAC_ADAPTER Adapter = MiniportAdapterContext;

    UNREFERENCED_PARAMETER(RestartParameters);

    NdisAcquireSpinLock(&Adapter->TxLock);
    NdisDprAcquireSpinLock(&Adapter->RxLock);
    ASSERT(Adapter->State == StmacStatePaused);
    ASSERT(Adapter->RxOutstanding == 0);
    Adapter->State = StmacStateRunning;
    NdisDprReleaseSpinLock(&Adapter->RxLock);
    NdisReleaseSpinLock(&Adapter->TxLock);
    return NDIS_STATUS_SUCCESS;
}

static VOID
NTAPI
StmacSendNetBufferLists(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ NDIS_PORT_NUMBER PortNumber,
    _In_ ULONG SendFlags)
{
    PSTMAC_ADAPTER Adapter = MiniportAdapterContext;
    PNET_BUFFER_LIST CompleteHead = NULL;
    PNET_BUFFER_LIST CompleteTail = NULL;
    PNET_BUFFER_LIST FailHead = NULL;
    PNET_BUFFER_LIST Nbl;
    PNET_BUFFER_LIST Next;
    NDIS_STATUS Status;
    BOOLEAN Dispatch = NDIS_TEST_SEND_AT_DISPATCH_LEVEL(SendFlags);
    BOOLEAN Posted = FALSE;
    ULONG CompleteFlags = Dispatch ? NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL : 0;

    UNREFERENCED_PARAMETER(PortNumber);

    if (Dispatch)
        NdisDprAcquireSpinLock(&Adapter->TxLock);
    else
        NdisAcquireSpinLock(&Adapter->TxLock);

    for (Nbl = NetBufferLists; Nbl != NULL; Nbl = Next)
    {
        Next = NET_BUFFER_LIST_NEXT_NBL(Nbl);
        NET_BUFFER_LIST_NEXT_NBL(Nbl) = NULL;

        if (Adapter->State != StmacStateRunning)
            Status = NDIS_STATUS_PAUSED;
        else if (!Adapter->Link.Up)
            Status = NDIS_STATUS_MEDIA_DISCONNECTED;
        else if ((Status = StmacValidateNbl(Adapter, Nbl)) != NDIS_STATUS_SUCCESS)
            Adapter->TxErrors++;

        if (Status != NDIS_STATUS_SUCCESS)
        {
            NET_BUFFER_LIST_STATUS(Nbl) = Status;
            NET_BUFFER_LIST_NEXT_NBL(Nbl) = FailHead;
            FailHead = Nbl;
            continue;
        }

        if (Adapter->TxQueueTail == NULL)
            Adapter->TxQueueHead = Nbl;
        else
            NET_BUFFER_LIST_NEXT_NBL(Adapter->TxQueueTail) = Nbl;
        Adapter->TxQueueTail = Nbl;
    }
    Posted = StmacDrainSendQueue(Adapter, &CompleteHead, &CompleteTail);

    if (Dispatch)
        NdisDprReleaseSpinLock(&Adapter->TxLock);
    else
        NdisReleaseSpinLock(&Adapter->TxLock);

    if (Posted)
        StmacWrite(Adapter, STMAC_DMA_TX_POLL_DEMAND, 1);
    if (CompleteHead != NULL)
        NdisMSendNetBufferListsComplete(Adapter->MiniportHandle, CompleteHead, CompleteFlags);
    if (FailHead != NULL)
        NdisMSendNetBufferListsComplete(Adapter->MiniportHandle, FailHead, CompleteFlags);
}

static VOID
NTAPI
StmacReturnNetBufferLists(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ ULONG ReturnFlags)
{
    StmacReleaseReceives(MiniportAdapterContext, NetBufferLists,
                         NDIS_TEST_RETURN_AT_DISPATCH_LEVEL(ReturnFlags));
}

static VOID
NTAPI
StmacCancelSend(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PVOID CancelId)
{
    PSTMAC_ADAPTER Adapter = MiniportAdapterContext;
    PNET_BUFFER_LIST Cancelled = NULL;
    PNET_BUFFER_LIST Kept = NULL;
    PNET_BUFFER_LIST KeptTail = NULL;
    PNET_BUFFER_LIST Nbl;
    PNET_BUFFER_LIST Next;

    NdisAcquireSpinLock(&Adapter->TxLock);
    for (Nbl = Adapter->TxQueueHead; Nbl != NULL; Nbl = Next)
    {
        Next = NET_BUFFER_LIST_NEXT_NBL(Nbl);
        if (NDIS_GET_NET_BUFFER_LIST_CANCEL_ID(Nbl) == CancelId)
        {
            NET_BUFFER_LIST_NEXT_NBL(Nbl) = Cancelled;
            Cancelled = Nbl;
            continue;
        }
        NET_BUFFER_LIST_NEXT_NBL(Nbl) = NULL;
        if (KeptTail == NULL)
            Kept = Nbl;
        else
            NET_BUFFER_LIST_NEXT_NBL(KeptTail) = Nbl;
        KeptTail = Nbl;
    }
    Adapter->TxQueueHead = Kept;
    Adapter->TxQueueTail = KeptTail;
    NdisReleaseSpinLock(&Adapter->TxLock);

    StmacCompleteNbls(Adapter, Cancelled, NDIS_STATUS_SEND_ABORTED, 0);
}

static BOOLEAN
NTAPI
StmacCheckForHang(
    _In_ NDIS_HANDLE MiniportAdapterContext)
{
    return ((PSTMAC_ADAPTER)MiniportAdapterContext)->HardwareFailed;
}

static NDIS_STATUS
NTAPI
StmacReset(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _Out_ PBOOLEAN AddressingReset)
{
    PSTMAC_ADAPTER Adapter = MiniportAdapterContext;
    PNET_BUFFER_LIST CompleteHead = NULL;
    PNET_BUFFER_LIST CompleteTail = NULL;
    NDIS_STATUS Status;
    BOOLEAN Posted = FALSE;

    *AddressingReset = FALSE;

    StmacWrite(Adapter, STMAC_DMA_INTERRUPT_ENABLE, 0);
    NdisAcquireSpinLock(&Adapter->TxLock);
    NdisDprAcquireSpinLock(&Adapter->RxLock);
    Status = StmacStartHardware(Adapter);
    NdisDprReleaseSpinLock(&Adapter->RxLock);
    if (Status == NDIS_STATUS_SUCCESS)
        Posted = StmacDrainSendQueue(Adapter, &CompleteHead, &CompleteTail);
    NdisReleaseSpinLock(&Adapter->TxLock);

    if (Status != NDIS_STATUS_SUCCESS)
        return Status;
    if (Posted)
        StmacWrite(Adapter, STMAC_DMA_TX_POLL_DEMAND, 1);
    StmacWrite(Adapter, STMAC_DMA_INTERRUPT_ENABLE, STMAC_DMA_INTERRUPTS);
    if (CompleteHead != NULL)
        NdisMSendNetBufferListsComplete(Adapter->MiniportHandle, CompleteHead, 0);
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS
StmacCopyQuery(
    _Inout_ PNDIS_OID_REQUEST OidRequest,
    _In_reads_bytes_(Length) const VOID *Source,
    _In_ ULONG Length)
{
    OidRequest->DATA.QUERY_INFORMATION.BytesWritten = 0;
    OidRequest->DATA.QUERY_INFORMATION.BytesNeeded = 0;
    if (OidRequest->DATA.QUERY_INFORMATION.InformationBufferLength < Length)
    {
        OidRequest->DATA.QUERY_INFORMATION.BytesNeeded = Length;
        return NDIS_STATUS_BUFFER_TOO_SHORT;
    }
    RtlCopyMemory(OidRequest->DATA.QUERY_INFORMATION.InformationBuffer, Source, Length);
    OidRequest->DATA.QUERY_INFORMATION.BytesWritten = Length;
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS
StmacQueryInformation(
    _In_ PSTMAC_ADAPTER Adapter,
    _Inout_ PNDIS_OID_REQUEST OidRequest)
{
    static const CHAR Description[] = "Intel Quark STMAC PCI Ethernet Adapter";
    NDIS_LINK_STATE LinkState;
    union
    {
        ULONG Ulong;
        USHORT Ushort;
        ULONG64 Ulong64;
        NDIS_MEDIUM Medium;
        NDIS_PHYSICAL_MEDIUM PhysicalMedium;
        NDIS_HARDWARE_STATUS HardwareStatus;
        NDIS_MEDIA_STATE MediaState;
    } Data;

    RtlZeroMemory(&Data, sizeof(Data));
    switch (OidRequest->DATA.QUERY_INFORMATION.Oid)
    {
        case OID_GEN_SUPPORTED_LIST:
            return StmacCopyQuery(OidRequest, StmacSupportedOids, sizeof(StmacSupportedOids));
        case OID_GEN_HARDWARE_STATUS:
            Data.HardwareStatus = NdisHardwareStatusReady;
            return StmacCopyQuery(OidRequest, &Data.HardwareStatus, sizeof(Data.HardwareStatus));
        case OID_GEN_MEDIA_SUPPORTED:
        case OID_GEN_MEDIA_IN_USE:
            Data.Medium = NdisMedium802_3;
            return StmacCopyQuery(OidRequest, &Data.Medium, sizeof(Data.Medium));
        case OID_GEN_PHYSICAL_MEDIUM:
            Data.PhysicalMedium = NdisPhysicalMedium802_3;
            return StmacCopyQuery(OidRequest, &Data.PhysicalMedium, sizeof(Data.PhysicalMedium));
        case OID_GEN_MAXIMUM_LOOKAHEAD:
        case OID_GEN_MAXIMUM_FRAME_SIZE:
            Data.Ulong = STMAC_MTU;
            return StmacCopyQuery(OidRequest, &Data.Ulong, sizeof(Data.Ulong));
        case OID_GEN_CURRENT_LOOKAHEAD:
            Data.Ulong = Adapter->Lookahead;
            return StmacCopyQuery(OidRequest, &Data.Ulong, sizeof(Data.Ulong));
        case OID_GEN_MAXIMUM_TOTAL_SIZE:
        case OID_GEN_TRANSMIT_BLOCK_SIZE:
        case OID_GEN_RECEIVE_BLOCK_SIZE:
            Data.Ulong = STMAC_MAX_FRAME;
            return StmacCopyQuery(OidRequest, &Data.Ulong, sizeof(Data.Ulong));
        case OID_GEN_LINK_SPEED:
            StmacFillLinkState(Adapter, &LinkState);
            Data.Ulong = Adapter->Link.Up ? (ULONG)(LinkState.XmitLinkSpeed / 100) : 0;
            return StmacCopyQuery(OidRequest, &Data.Ulong, sizeof(Data.Ulong));
        case OID_GEN_LINK_STATE:
            StmacFillLinkState(Adapter, &LinkState);
            return StmacCopyQuery(OidRequest, &LinkState, sizeof(LinkState));
        case OID_GEN_MEDIA_CONNECT_STATUS:
            Data.MediaState = Adapter->Link.Up ? NdisMediaStateConnected : NdisMediaStateDisconnected;
            return StmacCopyQuery(OidRequest, &Data.MediaState, sizeof(Data.MediaState));
        case OID_GEN_VENDOR_ID:
            Data.Ulong = ((ULONG)Adapter->PermanentAddress[0] << 16) |
                         ((ULONG)Adapter->PermanentAddress[1] << 8) |
                         Adapter->PermanentAddress[2];
            return StmacCopyQuery(OidRequest, &Data.Ulong, sizeof(Data.Ulong));
        case OID_GEN_VENDOR_DESCRIPTION:
            return StmacCopyQuery(OidRequest, Description, sizeof(Description));
        case OID_GEN_DRIVER_VERSION:
            Data.Ushort = 0x0600 | 30;
            return StmacCopyQuery(OidRequest, &Data.Ushort, sizeof(Data.Ushort));
        case OID_GEN_VENDOR_DRIVER_VERSION:
            Data.Ulong = STMAC_DRIVER_VERSION;
            return StmacCopyQuery(OidRequest, &Data.Ulong, sizeof(Data.Ulong));
        case OID_GEN_CURRENT_PACKET_FILTER:
            Data.Ulong = Adapter->PacketFilter;
            return StmacCopyQuery(OidRequest, &Data.Ulong, sizeof(Data.Ulong));
        case OID_GEN_MAC_OPTIONS:
            Data.Ulong = STMAC_MAC_OPTIONS;
            return StmacCopyQuery(OidRequest, &Data.Ulong, sizeof(Data.Ulong));
        case OID_GEN_XMIT_OK:
            Data.Ulong64 = Adapter->TxPackets;
            return StmacCopyQuery(OidRequest, &Data.Ulong64, sizeof(Data.Ulong64));
        case OID_GEN_RCV_OK:
            Data.Ulong64 = Adapter->RxPackets;
            return StmacCopyQuery(OidRequest, &Data.Ulong64, sizeof(Data.Ulong64));
        case OID_GEN_XMIT_ERROR:
            Data.Ulong64 = Adapter->TxErrors;
            return StmacCopyQuery(OidRequest, &Data.Ulong64, sizeof(Data.Ulong64));
        case OID_GEN_RCV_ERROR:
            Data.Ulong64 = Adapter->RxErrors;
            return StmacCopyQuery(OidRequest, &Data.Ulong64, sizeof(Data.Ulong64));
        case OID_GEN_RCV_NO_BUFFER:
            Data.Ulong64 = Adapter->RxNoBuffer;
            return StmacCopyQuery(OidRequest, &Data.Ulong64, sizeof(Data.Ulong64));
        case OID_802_3_PERMANENT_ADDRESS:
            return StmacCopyQuery(OidRequest, Adapter->PermanentAddress, STMAC_ETH_ADDRESS_LENGTH);
        case OID_802_3_CURRENT_ADDRESS:
            return StmacCopyQuery(OidRequest, Adapter->CurrentAddress, STMAC_ETH_ADDRESS_LENGTH);
        case OID_802_3_MULTICAST_LIST:
            return StmacCopyQuery(OidRequest, Adapter->MulticastList,
                                  Adapter->MulticastCount * STMAC_ETH_ADDRESS_LENGTH);
        case OID_802_3_MAXIMUM_LIST_SIZE:
            Data.Ulong = STMAC_MAX_MULTICAST;
            return StmacCopyQuery(OidRequest, &Data.Ulong, sizeof(Data.Ulong));
        default:
            return NDIS_STATUS_NOT_SUPPORTED;
    }
}

static NDIS_STATUS
StmacSetInformation(
    _In_ PSTMAC_ADAPTER Adapter,
    _Inout_ PNDIS_OID_REQUEST OidRequest)
{
    PVOID Buffer = OidRequest->DATA.SET_INFORMATION.InformationBuffer;
    ULONG Length = OidRequest->DATA.SET_INFORMATION.InformationBufferLength;
    ULONG Value;

    OidRequest->DATA.SET_INFORMATION.BytesRead = 0;
    OidRequest->DATA.SET_INFORMATION.BytesNeeded = 0;

    switch (OidRequest->DATA.SET_INFORMATION.Oid)
    {
        case OID_GEN_CURRENT_PACKET_FILTER:
            if (Length < sizeof(ULONG))
            {
                OidRequest->DATA.SET_INFORMATION.BytesNeeded = sizeof(ULONG);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            Value = *(PULONG)Buffer;
            if (Value & ~STMAC_SUPPORTED_FILTERS)
                return NDIS_STATUS_NOT_SUPPORTED;
            NdisAcquireSpinLock(&Adapter->RxLock);
            Adapter->PacketFilter = Value;
            StmacApplyPacketFilter(Adapter);
            NdisReleaseSpinLock(&Adapter->RxLock);
            OidRequest->DATA.SET_INFORMATION.BytesRead = sizeof(ULONG);
            return NDIS_STATUS_SUCCESS;

        case OID_GEN_CURRENT_LOOKAHEAD:
            if (Length < sizeof(ULONG))
            {
                OidRequest->DATA.SET_INFORMATION.BytesNeeded = sizeof(ULONG);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            Value = *(PULONG)Buffer;
            if (Value > STMAC_MTU)
                return NDIS_STATUS_INVALID_DATA;
            Adapter->Lookahead = Value;
            OidRequest->DATA.SET_INFORMATION.BytesRead = sizeof(ULONG);
            return NDIS_STATUS_SUCCESS;

        case OID_802_3_MULTICAST_LIST:
            if (Length % STMAC_ETH_ADDRESS_LENGTH)
                return NDIS_STATUS_INVALID_LENGTH;
            if (Length / STMAC_ETH_ADDRESS_LENGTH > STMAC_MAX_MULTICAST)
                return NDIS_STATUS_MULTICAST_FULL;
            NdisAcquireSpinLock(&Adapter->RxLock);
            RtlCopyMemory(Adapter->MulticastList, Buffer, Length);
            Adapter->MulticastCount = Length / STMAC_ETH_ADDRESS_LENGTH;
            StmacApplyPacketFilter(Adapter);
            NdisReleaseSpinLock(&Adapter->RxLock);
            OidRequest->DATA.SET_INFORMATION.BytesRead = Length;
            return NDIS_STATUS_SUCCESS;

        default:
            return NDIS_STATUS_NOT_SUPPORTED;
    }
}

static NDIS_STATUS
NTAPI
StmacOidRequest(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _Inout_ PNDIS_OID_REQUEST OidRequest)
{
    switch (OidRequest->RequestType)
    {
        case NdisRequestQueryInformation:
        case NdisRequestQueryStatistics:
            return StmacQueryInformation(MiniportAdapterContext, OidRequest);
        case NdisRequestSetInformation:
            return StmacSetInformation(MiniportAdapterContext, OidRequest);
        default:
            return NDIS_STATUS_NOT_SUPPORTED;
    }
}

static VOID
NTAPI
StmacCancelOidRequest(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PVOID RequestId)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(RequestId);
}

static VOID
NTAPI
StmacDevicePnPEventNotify(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_DEVICE_PNP_EVENT NetDevicePnPEvent)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(NetDevicePnPEvent);
}

static VOID
NTAPI
StmacShutdown(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ NDIS_SHUTDOWN_ACTION ShutdownAction)
{
    PSTMAC_ADAPTER Adapter = MiniportAdapterContext;

    UNREFERENCED_PARAMETER(ShutdownAction);

    StmacWrite(Adapter, STMAC_DMA_INTERRUPT_ENABLE, 0);
    StmacWrite(Adapter, STMAC_DMA_OPERATION_MODE, 0);
    StmacWrite(Adapter, STMAC_MAC_CONFIGURATION,
               StmacRead(Adapter, STMAC_MAC_CONFIGURATION) & ~(STMAC_CONFIG_TX_ENABLE | STMAC_CONFIG_RX_ENABLE));
}

static VOID
NTAPI
StmacUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);

    if (StmacDriverHandle != NULL)
    {
        NdisMDeregisterMiniportDriver(StmacDriverHandle);
        StmacDriverHandle = NULL;
    }
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    NDIS_MINIPORT_DRIVER_CHARACTERISTICS Characteristics;

    RtlZeroMemory(&Characteristics, sizeof(Characteristics));
    Characteristics.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_DRIVER_CHARACTERISTICS;
    Characteristics.Header.Revision = NDIS_MINIPORT_DRIVER_CHARACTERISTICS_REVISION_2;
    Characteristics.Header.Size = NDIS_SIZEOF_MINIPORT_DRIVER_CHARACTERISTICS_REVISION_2;
    Characteristics.MajorNdisVersion = 6;
    Characteristics.MinorNdisVersion = 30;
    Characteristics.MajorDriverVersion = 1;
    Characteristics.MinorDriverVersion = 0;
    Characteristics.InitializeHandlerEx = StmacInitializeEx;
    Characteristics.HaltHandlerEx = StmacHaltEx;
    Characteristics.UnloadHandler = StmacUnload;
    Characteristics.PauseHandler = StmacPause;
    Characteristics.RestartHandler = StmacRestart;
    Characteristics.OidRequestHandler = StmacOidRequest;
    Characteristics.SendNetBufferListsHandler = StmacSendNetBufferLists;
    Characteristics.ReturnNetBufferListsHandler = StmacReturnNetBufferLists;
    Characteristics.CancelSendHandler = StmacCancelSend;
    Characteristics.CheckForHangHandlerEx = StmacCheckForHang;
    Characteristics.ResetHandlerEx = StmacReset;
    Characteristics.DevicePnPEventNotifyHandler = StmacDevicePnPEventNotify;
    Characteristics.ShutdownHandlerEx = StmacShutdown;
    Characteristics.CancelOidRequestHandler = StmacCancelOidRequest;
    return NdisMRegisterMiniportDriver(DriverObject, RegistryPath, NULL, &Characteristics, &StmacDriverHandle);
}
