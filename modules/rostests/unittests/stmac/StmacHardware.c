/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Quark Ethernet driver encodes registers and descriptors as the X1000 datasheet defines them
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>
#include <windef.h>

#ifndef ASSERT
#define ASSERT(Expression) ok((Expression), "%s\n", #Expression)
#endif
#ifndef IN
#define IN
#endif
#ifndef OUT
#define OUT
#endif

#include <stmachw.h>

static
VOID
TestRegisterMap(VOID)
{
    ok_hex(STMAC_MAC_GMII_ADDRESS, 0x10);
    ok_hex(STMAC_MAC_ADDRESS0_HIGH, 0x40);
    ok_hex(STMAC_MAC_ADDRESS0_LOW, 0x44);
    ok_hex(STMAC_MMC_IPC_INTERRUPT_MASK, 0x200);
    ok_hex(STMAC_DMA_BUS_MODE, 0x1000);
    ok_hex(STMAC_DMA_STATUS, 0x1014);
    ok_hex(STMAC_DMA_INTERRUPT_ENABLE, 0x101C);
    ok_hex(STMAC_REGISTER_SPAN, 0x1060);
    ok_hex(STMAC_DMA_INTERRUPTS, 0x0001A0E1);
    ok_dec((ULONG)sizeof(STMAC_DESCRIPTOR), 16);
}

static
VOID
TestMulticastHash(VOID)
{
    static const UCHAR First[6] = { 0x1F, 0x52, 0x41, 0x9C, 0xB6, 0xAF };
    static const UCHAR Second[6] = { 0xA0, 0x0A, 0x98, 0x00, 0x00, 0x45 };
    ULONG High = 0;
    ULONG Low = 0;

    ok_hex(StmacHashIndex(First), 0x2C);
    ok_hex(StmacHashIndex(Second), 0x07);

    StmacHashAdd(First, &High, &Low);
    ok_hex(High, 1UL << 12);
    ok_hex(Low, 0);

    StmacHashAdd(Second, &High, &Low);
    ok_hex(High, 1UL << 12);
    ok_hex(Low, 1UL << 7);

    StmacHashAdd(First, &High, &Low);
    ok_hex(High, 1UL << 12);
    ok_hex(Low, 1UL << 7);
}

static
VOID
TestStationAddress(VOID)
{
    static const UCHAR Address[6] = { 0x00, 0x11, 0x22, 0x33, 0x44, 0x55 };
    static const UCHAR Zero[6] = { 0 };
    static const UCHAR Ones[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    static const UCHAR Group[6] = { 0x01, 0x00, 0x5E, 0x00, 0x00, 0x01 };
    static const UCHAR Local[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x01 };
    UCHAR Readback[6];

    ok_hex(StmacAddressLow(Address), 0x33221100);
    ok_hex(StmacAddressHigh(Address), 0x80005544);

    memset(Readback, 0xCC, sizeof(Readback));
    StmacAddressFromRegisters(0xFFFF5544, 0x33221100, Readback);
    ok(memcmp(Readback, Address, sizeof(Address)) == 0, "Address did not round-trip\n");

    ok(StmacAddressUsable(Address), "Unicast address rejected\n");
    ok(StmacAddressUsable(Local), "Locally administered address rejected\n");
    ok(!StmacAddressUsable(Zero), "All-zero address accepted\n");
    ok(!StmacAddressUsable(Ones), "Broadcast address accepted\n");
    ok(!StmacAddressUsable(Group), "Multicast address accepted\n");
}

static
VOID
TestGmiiCommand(VOID)
{
    ok_hex(StmacGmiiCommand(1, STMAC_MII_BMSR, FALSE), 0x0849);
    ok_hex(StmacGmiiCommand(0, STMAC_MII_BMCR, TRUE), 0x000B);
    ok_hex(StmacGmiiCommand(31, 31, TRUE), 0xFFCB);
}

static
VOID
TestReceiveStatus(VOID)
{
    ULONG Whole = STMAC_RDES0_FIRST | STMAC_RDES0_LAST;

    ok_dec(StmacRxFrameLength(64UL << 16), 60);
    ok_dec(StmacRxFrameLength(18UL << 16), 14);
    ok_dec(StmacRxFrameLength(17UL << 16), 0);
    ok_dec(StmacRxFrameLength(1518UL << 16), 1514);
    ok_dec(StmacRxFrameLength(1519UL << 16), 0);
    ok_dec(StmacRxFrameLength(0x3FFFUL << 16), 0);

    ok(StmacRxFrameGood(Whole | (64UL << 16)), "Good frame rejected\n");
    ok(!StmacRxFrameGood(STMAC_DESC_OWN | Whole | (64UL << 16)), "Owned descriptor accepted\n");
    ok(!StmacRxFrameGood(STMAC_RDES0_ERROR_SUMMARY | Whole | (64UL << 16)), "Errored frame accepted\n");
    ok(!StmacRxFrameGood(STMAC_RDES0_LAST | (64UL << 16)), "Frame without first descriptor accepted\n");
    ok(!StmacRxFrameGood(STMAC_RDES0_FIRST | (64UL << 16)), "Frame without last descriptor accepted\n");
    ok(!StmacRxFrameGood(Whole | (17UL << 16)), "Runt frame accepted\n");
}

static
VOID
TestTransmitStatus(VOID)
{
    ok_hex(StmacTxDescriptorStatus(FALSE), 0xF0000000);
    ok_hex(StmacTxDescriptorStatus(TRUE), 0xF0200000);
}

static
VOID
TestForcedLink(VOID)
{
    STMAC_LINK Link;

    ok_hex(StmacForcedControl(StmacSpeedDuplex10Half), 0x0000);
    ok_hex(StmacForcedControl(StmacSpeedDuplex10Full), 0x0100);
    ok_hex(StmacForcedControl(StmacSpeedDuplex100Half), 0x2000);
    ok_hex(StmacForcedControl(StmacSpeedDuplex100Full), 0x2100);

    ok(StmacForcedLink(STMAC_BMSR_LINK, StmacSpeedDuplex100Full, &Link), "Forced link down\n");
    ok(Link.Up && Link.Speed100 && Link.FullDuplex, "Forced 100 full: %u %u %u\n", Link.Up, Link.Speed100, Link.FullDuplex);

    ok(StmacForcedLink(STMAC_BMSR_LINK, StmacSpeedDuplex10Half, &Link), "Forced link down\n");
    ok(Link.Up && !Link.Speed100 && !Link.FullDuplex, "Forced 10 half: %u %u %u\n", Link.Up, Link.Speed100, Link.FullDuplex);

    ok(!StmacForcedLink(0, StmacSpeedDuplex100Full, &Link), "Forced link up without carrier\n");
    ok(!Link.Up && !Link.Speed100 && !Link.FullDuplex, "Down link: %u %u %u\n", Link.Up, Link.Speed100, Link.FullDuplex);
}

static
VOID
TestResolvedLink(VOID)
{
    USHORT Up = STMAC_BMSR_LINK | STMAC_BMSR_AUTONEG_COMPLETE;
    USHORT Anar = STMAC_ANAR_SELECTOR_8023 | STMAC_ANAR_ABILITIES;
    STMAC_LINK Link;

    ok(!StmacResolveLink(STMAC_BMSR_LINK, Anar, STMAC_ANAR_ABILITIES, &Link), "Resolved before autonegotiation completed\n");
    ok(!Link.Up, "Link up before autonegotiation completed\n");
    ok(!StmacResolveLink(STMAC_BMSR_AUTONEG_COMPLETE, Anar, STMAC_ANAR_ABILITIES, &Link), "Resolved without carrier\n");

    ok(StmacResolveLink(Up, Anar, STMAC_ANAR_ABILITIES, &Link), "No common mode\n");
    ok(Link.Speed100 && Link.FullDuplex, "Expected 100 full: %u %u\n", Link.Speed100, Link.FullDuplex);

    ok(StmacResolveLink(Up, Anar, STMAC_ANAR_100_HALF | STMAC_ANAR_10_FULL, &Link), "No common mode\n");
    ok(Link.Speed100 && !Link.FullDuplex, "Expected 100 half: %u %u\n", Link.Speed100, Link.FullDuplex);

    ok(StmacResolveLink(Up, Anar, STMAC_ANAR_10_FULL | STMAC_ANAR_10_HALF, &Link), "No common mode\n");
    ok(!Link.Speed100 && Link.FullDuplex, "Expected 10 full: %u %u\n", Link.Speed100, Link.FullDuplex);

    ok(StmacResolveLink(Up, Anar, STMAC_ANAR_10_HALF, &Link), "No common mode\n");
    ok(!Link.Speed100 && !Link.FullDuplex, "Expected 10 half: %u %u\n", Link.Speed100, Link.FullDuplex);

    ok(StmacResolveLink(Up, STMAC_ANAR_SELECTOR_8023 | STMAC_ANAR_10_FULL, STMAC_ANAR_ABILITIES, &Link), "No common mode\n");
    ok(!Link.Speed100 && Link.FullDuplex, "Expected our 10 full: %u %u\n", Link.Speed100, Link.FullDuplex);

    ok(!StmacResolveLink(Up, Anar, STMAC_ANAR_SELECTOR_8023, &Link), "Resolved with no common mode\n");
    ok(!Link.Up, "Link up with no common mode\n");
}

static
VOID
TestMacConfiguration(VOID)
{
    STMAC_LINK Link;

    Link.Up = TRUE;
    Link.Speed100 = FALSE;
    Link.FullDuplex = FALSE;
    ok_hex(StmacMacConfiguration(0x0000C80C, &Link), 0x0000800C);

    Link.Speed100 = TRUE;
    Link.FullDuplex = TRUE;
    ok_hex(StmacMacConfiguration(0x0000000C, &Link), 0x0000480C);

    Link.Speed100 = FALSE;
    ok_hex(StmacMacConfiguration(0x0000400C, &Link), 0x0000080C);
}

START_TEST(StmacHardware)
{
    TestRegisterMap();
    TestMulticastHash();
    TestStationAddress();
    TestGmiiCommand();
    TestReceiveStatus();
    TestTransmitStatus();
    TestForcedLink();
    TestResolvedLink();
    TestMacConfiguration();
}
