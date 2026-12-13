/*
 * PROJECT:     LiberNT Intel Quark Ethernet driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DesignWare MAC registers, descriptors and PHY link logic, shared with the unit test
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

#define STMAC_MAC_CONFIGURATION         0x0000
#define STMAC_MAC_FRAME_FILTER          0x0004
#define STMAC_MAC_HASH_HIGH             0x0008
#define STMAC_MAC_HASH_LOW              0x000C
#define STMAC_MAC_GMII_ADDRESS          0x0010
#define STMAC_MAC_GMII_DATA             0x0014
#define STMAC_MAC_FLOW_CONTROL          0x0018
#define STMAC_MAC_INTERRUPT_STATUS      0x0038
#define STMAC_MAC_INTERRUPT_MASK        0x003C
#define STMAC_MAC_ADDRESS0_HIGH         0x0040
#define STMAC_MAC_ADDRESS0_LOW          0x0044
#define STMAC_MMC_RX_INTERRUPT_MASK     0x010C
#define STMAC_MMC_TX_INTERRUPT_MASK     0x0110
#define STMAC_MMC_IPC_INTERRUPT_MASK    0x0200
#define STMAC_DMA_BUS_MODE              0x1000
#define STMAC_DMA_TX_POLL_DEMAND        0x1004
#define STMAC_DMA_RX_POLL_DEMAND        0x1008
#define STMAC_DMA_RX_LIST               0x100C
#define STMAC_DMA_TX_LIST               0x1010
#define STMAC_DMA_STATUS                0x1014
#define STMAC_DMA_OPERATION_MODE        0x1018
#define STMAC_DMA_INTERRUPT_ENABLE      0x101C
#define STMAC_DMA_MISSED_FRAMES         0x1020
#define STMAC_REGISTER_SPAN             0x1060

#define STMAC_CONFIG_SPEED_100          (1UL << 14)
#define STMAC_CONFIG_FULL_DUPLEX        (1UL << 11)
#define STMAC_CONFIG_TX_ENABLE          (1UL << 3)
#define STMAC_CONFIG_RX_ENABLE          (1UL << 2)

#define STMAC_FILTER_DISABLE_BROADCAST  (1UL << 5)
#define STMAC_FILTER_PASS_MULTICAST     (1UL << 4)
#define STMAC_FILTER_HASH_MULTICAST     (1UL << 2)
#define STMAC_FILTER_PROMISCUOUS        (1UL << 0)

#define STMAC_GMII_PHY_SHIFT            11
#define STMAC_GMII_REGISTER_SHIFT       6
#define STMAC_GMII_CLOCK_SHIFT          2
#define STMAC_GMII_CLOCK_QUARK          2
#define STMAC_GMII_WRITE                (1UL << 1)
#define STMAC_GMII_BUSY                 (1UL << 0)
#define STMAC_PHY_ADDRESSES             32
#define STMAC_PHY_REGISTERS             32

#define STMAC_MAC_INTERRUPT_TIMESTAMP   (1UL << 9)
#define STMAC_ADDRESS_HIGH_ENABLE       (1UL << 31)

#define STMAC_BUS_SOFTWARE_RESET        (1UL << 0)
#define STMAC_BUS_PBL_SHIFT             8
#define STMAC_BUS_FIXED_BURST           (1UL << 16)
#define STMAC_BUS_PBL                   8

#define STMAC_DMA_STATUS_TI             (1UL << 0)
#define STMAC_DMA_STATUS_TPS            (1UL << 1)
#define STMAC_DMA_STATUS_TU             (1UL << 2)
#define STMAC_DMA_STATUS_UNF            (1UL << 5)
#define STMAC_DMA_STATUS_RI             (1UL << 6)
#define STMAC_DMA_STATUS_RU             (1UL << 7)
#define STMAC_DMA_STATUS_RPS            (1UL << 8)
#define STMAC_DMA_STATUS_FBI            (1UL << 13)
#define STMAC_DMA_STATUS_AIS            (1UL << 15)
#define STMAC_DMA_STATUS_NIS            (1UL << 16)
#define STMAC_DMA_STATUS_CLEARABLE      0x0001FFFFUL

#define STMAC_DMA_INTERRUPTS            (STMAC_DMA_STATUS_NIS | STMAC_DMA_STATUS_AIS | \
                                         STMAC_DMA_STATUS_FBI | STMAC_DMA_STATUS_RU | \
                                         STMAC_DMA_STATUS_RI | STMAC_DMA_STATUS_UNF | \
                                         STMAC_DMA_STATUS_TI)

#define STMAC_OPERATION_RX_STORE_FORWARD (1UL << 25)
#define STMAC_OPERATION_TX_STORE_FORWARD (1UL << 21)
#define STMAC_OPERATION_FLUSH_TX         (1UL << 20)
#define STMAC_OPERATION_START_TX         (1UL << 13)
#define STMAC_OPERATION_SECOND_FRAME     (1UL << 2)
#define STMAC_OPERATION_START_RX         (1UL << 1)

#define STMAC_DESC_OWN                  (1UL << 31)

#define STMAC_TDES0_INTERRUPT           (1UL << 30)
#define STMAC_TDES0_LAST                (1UL << 29)
#define STMAC_TDES0_FIRST               (1UL << 28)
#define STMAC_TDES0_END_OF_RING         (1UL << 21)
#define STMAC_TDES0_ERROR_SUMMARY       (1UL << 15)
#define STMAC_TDES1_SIZE_MASK           0x1FFFUL

#define STMAC_RDES0_LENGTH_SHIFT        16
#define STMAC_RDES0_LENGTH_MASK         0x3FFFUL
#define STMAC_RDES0_ERROR_SUMMARY       (1UL << 15)
#define STMAC_RDES0_FIRST               (1UL << 9)
#define STMAC_RDES0_LAST                (1UL << 8)
#define STMAC_RDES1_END_OF_RING         (1UL << 15)
#define STMAC_RDES1_SIZE_MASK           0x1FFFUL

#define STMAC_ETH_ADDRESS_LENGTH        6
#define STMAC_ETH_HEADER_LENGTH         14
#define STMAC_FCS_LENGTH                4
#define STMAC_MAX_FRAME                 1514
#define STMAC_BUFFER_SIZE               1536

#define STMAC_MII_BMCR                  0
#define STMAC_MII_BMSR                  1
#define STMAC_MII_PHYID1                2
#define STMAC_MII_PHYID2                3
#define STMAC_MII_ANAR                  4
#define STMAC_MII_ANLPAR                5

#define STMAC_BMCR_RESET                0x8000
#define STMAC_BMCR_SPEED_100            0x2000
#define STMAC_BMCR_AUTONEG_ENABLE       0x1000
#define STMAC_BMCR_AUTONEG_RESTART      0x0200
#define STMAC_BMCR_FULL_DUPLEX          0x0100
#define STMAC_BMSR_AUTONEG_COMPLETE     0x0020
#define STMAC_BMSR_LINK                 0x0004
#define STMAC_ANAR_SELECTOR_8023        0x0001
#define STMAC_ANAR_10_HALF              0x0020
#define STMAC_ANAR_10_FULL              0x0040
#define STMAC_ANAR_100_HALF             0x0080
#define STMAC_ANAR_100_FULL             0x0100
#define STMAC_ANAR_ABILITIES            (STMAC_ANAR_10_HALF | STMAC_ANAR_10_FULL | \
                                         STMAC_ANAR_100_HALF | STMAC_ANAR_100_FULL)

typedef struct _STMAC_DESCRIPTOR
{
    volatile ULONG Status;
    volatile ULONG Control;
    volatile ULONG Buffer1;
    volatile ULONG Buffer2;
} STMAC_DESCRIPTOR, *PSTMAC_DESCRIPTOR;

C_ASSERT(sizeof(STMAC_DESCRIPTOR) == 16);

typedef enum _STMAC_SPEED_DUPLEX
{
    StmacSpeedDuplexAuto,
    StmacSpeedDuplex10Half,
    StmacSpeedDuplex10Full,
    StmacSpeedDuplex100Half,
    StmacSpeedDuplex100Full,
    StmacSpeedDuplexCount
} STMAC_SPEED_DUPLEX;

typedef struct _STMAC_LINK
{
    BOOLEAN Up;
    BOOLEAN Speed100;
    BOOLEAN FullDuplex;
} STMAC_LINK, *PSTMAC_LINK;

static __inline ULONG
StmacHashIndex(
    IN const UCHAR *Address)
{
    ULONG Crc = 0xFFFFFFFFUL;
    ULONG Reflected = 0;
    ULONG Index;
    ULONG Bit;

    for (Index = 0; Index < STMAC_ETH_ADDRESS_LENGTH; Index++)
    {
        Crc ^= Address[Index];
        for (Bit = 0; Bit < 8; Bit++)
            Crc = (Crc >> 1) ^ ((Crc & 1) ? 0xEDB88320UL : 0);
    }
    Crc = ~Crc;

    for (Bit = 0; Bit < 32; Bit++)
    {
        Reflected = (Reflected << 1) | (Crc & 1);
        Crc >>= 1;
    }
    return Reflected >> 26;
}

static __inline VOID
StmacHashAdd(
    IN const UCHAR *Address,
    IN OUT PULONG HashHigh,
    IN OUT PULONG HashLow)
{
    ULONG Index = StmacHashIndex(Address);

    ASSERT(Index < 64);
    if (Index & 0x20)
        *HashHigh |= 1UL << (Index & 0x1F);
    else
        *HashLow |= 1UL << (Index & 0x1F);
}

static __inline ULONG
StmacAddressLow(
    IN const UCHAR *Address)
{
    return (ULONG)Address[0] | ((ULONG)Address[1] << 8) |
           ((ULONG)Address[2] << 16) | ((ULONG)Address[3] << 24);
}

static __inline ULONG
StmacAddressHigh(
    IN const UCHAR *Address)
{
    return STMAC_ADDRESS_HIGH_ENABLE | (ULONG)Address[4] | ((ULONG)Address[5] << 8);
}

static __inline VOID
StmacAddressFromRegisters(
    IN ULONG High,
    IN ULONG Low,
    OUT PUCHAR Address)
{
    Address[0] = (UCHAR)Low;
    Address[1] = (UCHAR)(Low >> 8);
    Address[2] = (UCHAR)(Low >> 16);
    Address[3] = (UCHAR)(Low >> 24);
    Address[4] = (UCHAR)High;
    Address[5] = (UCHAR)(High >> 8);
}

static __inline BOOLEAN
StmacAddressUsable(
    IN const UCHAR *Address)
{
    ULONG Index;
    UCHAR Or = 0;
    UCHAR And = 0xFF;

    for (Index = 0; Index < STMAC_ETH_ADDRESS_LENGTH; Index++)
    {
        Or |= Address[Index];
        And &= Address[Index];
    }
    return Or != 0 && And != 0xFF && !(Address[0] & 1);
}

static __inline ULONG
StmacGmiiCommand(
    IN ULONG Phy,
    IN ULONG Register,
    IN BOOLEAN Write)
{
    ASSERT(Phy < STMAC_PHY_ADDRESSES);
    ASSERT(Register < STMAC_PHY_REGISTERS);
    return (Phy << STMAC_GMII_PHY_SHIFT) | (Register << STMAC_GMII_REGISTER_SHIFT) |
           (STMAC_GMII_CLOCK_QUARK << STMAC_GMII_CLOCK_SHIFT) |
           (Write ? STMAC_GMII_WRITE : 0) | STMAC_GMII_BUSY;
}

static __inline ULONG
StmacRxFrameLength(
    IN ULONG Status)
{
    ULONG Length = (Status >> STMAC_RDES0_LENGTH_SHIFT) & STMAC_RDES0_LENGTH_MASK;

    if (Length < STMAC_ETH_HEADER_LENGTH + STMAC_FCS_LENGTH ||
        Length > STMAC_MAX_FRAME + STMAC_FCS_LENGTH)
    {
        return 0;
    }
    return Length - STMAC_FCS_LENGTH;
}

static __inline BOOLEAN
StmacRxFrameGood(
    IN ULONG Status)
{
    ULONG Wanted = STMAC_RDES0_FIRST | STMAC_RDES0_LAST;

    if (Status & STMAC_DESC_OWN)
        return FALSE;
    if ((Status & (Wanted | STMAC_RDES0_ERROR_SUMMARY)) != Wanted)
        return FALSE;
    return StmacRxFrameLength(Status) != 0;
}

static __inline ULONG
StmacTxDescriptorStatus(
    IN BOOLEAN EndOfRing)
{
    return STMAC_DESC_OWN | STMAC_TDES0_INTERRUPT | STMAC_TDES0_LAST | STMAC_TDES0_FIRST |
           (EndOfRing ? STMAC_TDES0_END_OF_RING : 0);
}

static __inline USHORT
StmacForcedControl(
    IN STMAC_SPEED_DUPLEX SpeedDuplex)
{
    ASSERT(SpeedDuplex > StmacSpeedDuplexAuto && SpeedDuplex < StmacSpeedDuplexCount);
    return ((SpeedDuplex == StmacSpeedDuplex100Half || SpeedDuplex == StmacSpeedDuplex100Full) ? STMAC_BMCR_SPEED_100 : 0) |
           ((SpeedDuplex == StmacSpeedDuplex10Full || SpeedDuplex == StmacSpeedDuplex100Full) ? STMAC_BMCR_FULL_DUPLEX : 0);
}

static __inline BOOLEAN
StmacForcedLink(
    IN USHORT Bmsr,
    IN STMAC_SPEED_DUPLEX SpeedDuplex,
    OUT PSTMAC_LINK Link)
{
    USHORT Control = StmacForcedControl(SpeedDuplex);

    Link->Up = (Bmsr & STMAC_BMSR_LINK) != 0;
    Link->Speed100 = Link->Up && (Control & STMAC_BMCR_SPEED_100) != 0;
    Link->FullDuplex = Link->Up && (Control & STMAC_BMCR_FULL_DUPLEX) != 0;
    return Link->Up;
}

static __inline BOOLEAN
StmacResolveLink(
    IN USHORT Bmsr,
    IN USHORT Anar,
    IN USHORT Anlpar,
    OUT PSTMAC_LINK Link)
{
    USHORT Common = Anar & Anlpar & STMAC_ANAR_ABILITIES;

    Link->Up = FALSE;
    Link->Speed100 = FALSE;
    Link->FullDuplex = FALSE;

    if (!(Bmsr & STMAC_BMSR_LINK) || !(Bmsr & STMAC_BMSR_AUTONEG_COMPLETE))
        return FALSE;

    if (Common & STMAC_ANAR_100_FULL)
        Link->Speed100 = Link->FullDuplex = TRUE;
    else if (Common & STMAC_ANAR_100_HALF)
        Link->Speed100 = TRUE;
    else if (Common & STMAC_ANAR_10_FULL)
        Link->FullDuplex = TRUE;
    else if (!(Common & STMAC_ANAR_10_HALF))
        return FALSE;

    Link->Up = TRUE;
    return TRUE;
}

static __inline ULONG
StmacMacConfiguration(
    IN ULONG Value,
    IN const STMAC_LINK *Link)
{
    Value &= ~(STMAC_CONFIG_SPEED_100 | STMAC_CONFIG_FULL_DUPLEX);
    if (Link->Speed100)
        Value |= STMAC_CONFIG_SPEED_100;
    if (Link->FullDuplex)
        Value |= STMAC_CONFIG_FULL_DUPLEX;
    return Value;
}
