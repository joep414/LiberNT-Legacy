/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Quark legacy GPIO driver maps its eight pins onto the core and resume well registers
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winioctl.h>

#ifndef ASSERT
#define ASSERT(Expression) ok((Expression), "%s\n", #Expression)
#endif
#ifndef IN
#define IN
#endif
#ifndef OUT
#define OUT
#endif

#include <quarklgpiohw.h>

static
VOID
TestRegisterMap(VOID)
{
    ok_hex(QuarkLgpioWellBase(QuarkLgpioCoreWell) + QUARKLGPIO_WELL_ENABLE, 0x00);
    ok_hex(QuarkLgpioWellBase(QuarkLgpioCoreWell) + QUARKLGPIO_WELL_DIRECTION, 0x04);
    ok_hex(QuarkLgpioWellBase(QuarkLgpioCoreWell) + QUARKLGPIO_WELL_LEVEL, 0x08);
    ok_hex(QuarkLgpioWellBase(QuarkLgpioResumeWell) + QUARKLGPIO_WELL_ENABLE, 0x20);
    ok_hex(QuarkLgpioWellBase(QuarkLgpioResumeWell) + QUARKLGPIO_WELL_DIRECTION, 0x24);
    ok_hex(QuarkLgpioWellBase(QuarkLgpioResumeWell) + QUARKLGPIO_WELL_LEVEL, 0x28);
    ok_hex((ULONG)QUARKLGPIO_REGISTER_SPAN, 0x2C);
    ok_dec(QUARKLGPIO_TOTAL_PINS, 8);
}

static
VOID
TestPinMask(VOID)
{
    ok(QuarkLgpioValidMask(0), "empty mask rejected\n");
    ok(QuarkLgpioValidMask(0xFF), "pins 0-7 rejected\n");
    ok(!QuarkLgpioValidMask(0x100), "pin 8 accepted\n");
    ok(!QuarkLgpioValidMask(1ULL << 63), "pin 63 accepted\n");
}

static
VOID
TestWellBits(VOID)
{
    ULONG Pin;

    ok_hex(QuarkLgpioWellBits(QuarkLgpioCoreWell, 1ULL << 0), 0x1);
    ok_hex(QuarkLgpioWellBits(QuarkLgpioCoreWell, 1ULL << 1), 0x2);
    ok_hex(QuarkLgpioWellBits(QuarkLgpioCoreWell, 1ULL << 2), 0x0);
    ok_hex(QuarkLgpioWellBits(QuarkLgpioResumeWell, 1ULL << 1), 0x0);
    ok_hex(QuarkLgpioWellBits(QuarkLgpioResumeWell, 1ULL << 2), 0x1);
    ok_hex(QuarkLgpioWellBits(QuarkLgpioResumeWell, 1ULL << 7), 0x20);
    ok_hex(QuarkLgpioWellBits(QuarkLgpioCoreWell, 0xFF), 0x3);
    ok_hex(QuarkLgpioWellBits(QuarkLgpioResumeWell, 0xFF), 0x3F);

    ok(QuarkLgpioPinMask(0x3, 0x3F) == 0xFF, "all pins do not combine to 0xFF\n");
    ok(QuarkLgpioPinMask(0x1, 0x20) == 0x81, "GPIO8 and GPIO_SUS5 do not combine to 0x81\n");
    ok(QuarkLgpioPinMask(0xFFFFFFFF, 0) == 0x3, "reserved core bits leak into the pin mask\n");
    ok(QuarkLgpioPinMask(0, 0xFFFFFFFF) == 0xFC, "reserved resume bits leak into the pin mask\n");

    for (Pin = 0; Pin < QUARKLGPIO_TOTAL_PINS; Pin++)
    {
        ULONG64 Mask = 1ULL << Pin;
        ok(QuarkLgpioPinMask(QuarkLgpioWellBits(QuarkLgpioCoreWell, Mask),
                             QuarkLgpioWellBits(QuarkLgpioResumeWell, Mask)) == Mask,
           "pin %lu does not round-trip\n", Pin);
    }
}

static
VOID
TestUpdate(VOID)
{
    ok_hex(QuarkLgpioUpdate(QuarkLgpioResumeWell, 0x15, 0x02, 0x01), 0x16);
    ok_hex(QuarkLgpioUpdate(QuarkLgpioResumeWell, 0x3F, 0, 0x20), 0x1F);
    ok_hex(QuarkLgpioUpdate(QuarkLgpioCoreWell, 0x0, 0x2, 0), 0x2);
    ok_hex(QuarkLgpioUpdate(QuarkLgpioCoreWell, 0xFFFFFFFF, 0, 0x1), 0x2);
    ok_hex(QuarkLgpioUpdate(QuarkLgpioResumeWell, 0xFFFFFFC0, 0x1, 0), 0x1);
}

START_TEST(LegacyGpioPins)
{
    TestRegisterMap();
    TestPinMask();
    TestWellBits();
    TestUpdate();
}
