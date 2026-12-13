/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Quark legacy GPIO driver answers on the device name and requests the Galileo Wiring SDK sends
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

#define ENABLE      (QUARKLGPIO_WELL_ENABLE / sizeof(ULONG))
#define DIRECTION   (QUARKLGPIO_WELL_DIRECTION / sizeof(ULONG))
#define LEVEL       (QUARKLGPIO_WELL_LEVEL / sizeof(ULONG))

static
VOID
TestAlias(VOID)
{
    static const WCHAR Expected[] =
        L"\\DosDevices\\ACPI#INT3488#4&431f7f5&0#{091a7d51-bb55-42e4-ae25-1d0b563fa177}";
    static const WCHAR Alias[] = QUARKLGPIO_COMPAT_ALIAS;
    ULONG Index;

    ok_dec(ARRAYSIZE(Alias), ARRAYSIZE(Expected));
    for (Index = 0; Index < ARRAYSIZE(Expected) && Index < ARRAYSIZE(Alias); Index++)
    {
        if (Alias[Index] != Expected[Index])
        {
            ok(FALSE, "alias differs at character %lu\n", Index);
            break;
        }
    }
}

static
VOID
TestInterface(VOID)
{
    ok_hex(IOCTL_QUARKLGPIO_GET_DIR, 0x04240400);
    ok_hex(IOCTL_QUARKLGPIO_SET_DIR, 0x04248404);
    ok_hex(IOCTL_QUARKLGPIO_SET_DIR_INPUT, 0x04248408);
    ok_hex(IOCTL_QUARKLGPIO_SET_DIR_OUTPUT, 0x0424840C);
    ok_hex(IOCTL_QUARKLGPIO_READ_PINS, 0x04240800);
    ok_hex(IOCTL_QUARKLGPIO_WRITE_PINS, 0x04248804);
    ok_hex(IOCTL_QUARKLGPIO_SET_PINS_HIGH, 0x04248808);
    ok_hex(IOCTL_QUARKLGPIO_SET_PINS_LOW, 0x0424880C);
    ok_dec(sizeof(QUARKLGPIO_INPUT_BUFFER), 8);
    ok_dec(FIELD_OFFSET(QUARKLGPIO_INPUT_BUFFER, Mask), 4);

    ok_dec(QuarkLgpioCompatOperation(IOCTL_QUARKLGPIO_GET_DIR), QuarkLgpioCompatGetDirection);
    ok_dec(QuarkLgpioCompatOperation(IOCTL_QUARKLGPIO_SET_DIR_INPUT), QuarkLgpioCompatSetInput);
    ok_dec(QuarkLgpioCompatOperation(IOCTL_QUARKLGPIO_SET_DIR_OUTPUT), QuarkLgpioCompatSetOutput);
    ok_dec(QuarkLgpioCompatOperation(IOCTL_QUARKLGPIO_READ_PINS), QuarkLgpioCompatReadPins);
    ok_dec(QuarkLgpioCompatOperation(IOCTL_QUARKLGPIO_SET_PINS_HIGH), QuarkLgpioCompatSetHigh);
    ok_dec(QuarkLgpioCompatOperation(IOCTL_QUARKLGPIO_SET_PINS_LOW), QuarkLgpioCompatSetLow);
    ok_dec(QuarkLgpioCompatOperation(IOCTL_QUARKLGPIO_SET_DIR), QuarkLgpioCompatUnsupported);
    ok_dec(QuarkLgpioCompatOperation(IOCTL_QUARKLGPIO_WRITE_PINS), QuarkLgpioCompatUnsupported);
    ok_dec(QuarkLgpioCompatOperation(0x04230400), QuarkLgpioCompatInvalid);
    ok_dec(QuarkLgpioCompatOperation(0x04244400), QuarkLgpioCompatInvalid);
    ok_dec(QuarkLgpioCompatOperation(0), QuarkLgpioCompatInvalid);

    ok(QuarkLgpioCompatReads(QuarkLgpioCompatGetDirection), "GET_DIR does not read\n");
    ok(QuarkLgpioCompatReads(QuarkLgpioCompatReadPins), "READ_PINS does not read\n");
    ok(!QuarkLgpioCompatReads(QuarkLgpioCompatSetInput), "SET_DIR_INPUT reads\n");
    ok(!QuarkLgpioCompatReads(QuarkLgpioCompatSetOutput), "SET_DIR_OUTPUT reads\n");
    ok(!QuarkLgpioCompatReads(QuarkLgpioCompatSetHigh), "SET_PINS_HIGH reads\n");
    ok(!QuarkLgpioCompatReads(QuarkLgpioCompatSetLow), "SET_PINS_LOW reads\n");
}

static
VOID
TestBanks(VOID)
{
    QUARKLGPIO_WELL Well;
    ULONG64 PinMask;

    ok(QuarkLgpioCompatWell(QUARKLGPIO_BANK_COREWELL, &Well) && Well == QuarkLgpioCoreWell, "core bank\n");
    ok(QuarkLgpioCompatWell(QUARKLGPIO_BANK_RESUMEWELL, &Well) && Well == QuarkLgpioResumeWell, "resume bank\n");
    ok(!QuarkLgpioCompatWell(2, &Well), "bank 2 accepted\n");
    ok(!QuarkLgpioCompatWell(0xFFFFFFFF, &Well), "bank -1 accepted\n");

    ok(QuarkLgpioCompatPinMask(QuarkLgpioCoreWell, 0x1, &PinMask) && PinMask == 0x1, "GPIO8\n");
    ok(QuarkLgpioCompatPinMask(QuarkLgpioCoreWell, 0x3, &PinMask) && PinMask == 0x3, "GPIO[9:8]\n");
    ok(!QuarkLgpioCompatPinMask(QuarkLgpioCoreWell, 0x4, &PinMask) && PinMask == 0, "core bit 2 accepted\n");
    ok(QuarkLgpioCompatPinMask(QuarkLgpioResumeWell, 0x1, &PinMask) && PinMask == 0x4, "GPIO_SUS0\n");
    ok(QuarkLgpioCompatPinMask(QuarkLgpioResumeWell, 0x20, &PinMask) && PinMask == 0x80, "GPIO_SUS5\n");
    ok(QuarkLgpioCompatPinMask(QuarkLgpioResumeWell, 0x3F, &PinMask) && PinMask == 0xFC, "GPIO_SUS[5:0]\n");
    ok(!QuarkLgpioCompatPinMask(QuarkLgpioResumeWell, 0x40, &PinMask) && PinMask == 0, "resume bit 6 accepted\n");
    ok(QuarkLgpioCompatPinMask(QuarkLgpioResumeWell, 0, &PinMask) && PinMask == 0, "empty mask\n");
}

static
VOID
TestBusy(VOID)
{
    UCHAR Connections[QUARKLGPIO_TOTAL_PINS] = { 0 };

    ok(!QuarkLgpioCompatBusy(Connections, 0xFF), "idle pins busy\n");
    Connections[3] = 1;
    ok(QuarkLgpioCompatBusy(Connections, 1ULL << 3), "connected GPIO_SUS1 not busy\n");
    ok(!QuarkLgpioCompatBusy(Connections, 0xF7), "other pins busy\n");
    Connections[3] = 0;
    Connections[0] = 2;
    ok(QuarkLgpioCompatBusy(Connections, 0x3), "shared GPIO8 not busy\n");
    ok(!QuarkLgpioCompatBusy(Connections, 0), "empty mask busy\n");
}

static
VOID
TestExecute(VOID)
{
    ULONG Registers[QUARKLGPIO_WELL_REGISTERS];
    ULONG Result;

    Registers[ENABLE] = 0; Registers[DIRECTION] = 0x3; Registers[LEVEL] = 0;
    ok_hex(QuarkLgpioCompatExecute(QuarkLgpioCompatSetOutput, QuarkLgpioCoreWell, 0x2, Registers, &Result), 0x3);
    ok_hex(Registers[ENABLE], 0x2);
    ok_hex(Registers[DIRECTION], 0x1);
    ok_hex(Registers[LEVEL], 0);

    Registers[ENABLE] = 0x3F; Registers[DIRECTION] = 0x3E; Registers[LEVEL] = 0x11;
    ok_hex(QuarkLgpioCompatExecute(QuarkLgpioCompatSetInput, QuarkLgpioResumeWell, 0x1, Registers, &Result), 0x2);
    ok_hex(Registers[DIRECTION], 0x3F);
    ok_hex(QuarkLgpioCompatExecute(QuarkLgpioCompatSetHigh, QuarkLgpioResumeWell, 0x4, Registers, &Result), 0x4);
    ok_hex(Registers[LEVEL], 0x15);
    ok_hex(QuarkLgpioCompatExecute(QuarkLgpioCompatSetHigh, QuarkLgpioResumeWell, 0x4, Registers, &Result), 0);
    ok_hex(QuarkLgpioCompatExecute(QuarkLgpioCompatSetLow, QuarkLgpioResumeWell, 0x10, Registers, &Result), 0x4);
    ok_hex(Registers[LEVEL], 0x05);

    Registers[ENABLE] = 0xFFFFFFFF; Registers[DIRECTION] = 0xFFFFFFFE; Registers[LEVEL] = 0xFFFFFF95;
    ok_hex(QuarkLgpioCompatExecute(QuarkLgpioCompatGetDirection, QuarkLgpioCoreWell, 0, Registers, &Result), 0);
    ok_hex(Result, 0x2);
    ok_hex(QuarkLgpioCompatExecute(QuarkLgpioCompatReadPins, QuarkLgpioResumeWell, 0, Registers, &Result), 0);
    ok_hex(Result, 0x15);
    ok_hex(Registers[DIRECTION], 0xFFFFFFFE);
    ok_hex(Registers[LEVEL], 0xFFFFFF95);
}

static
VOID
TestLibrary(VOID)
{
    ULONG Registers[QuarkLgpioWellCount][QUARKLGPIO_WELL_REGISTERS] = { { 0 } };
    QUARKLGPIO_WELL Well;
    ULONG Others;
    ULONG Result;
    ULONG Bit;

    for (Well = QuarkLgpioCoreWell; Well < QuarkLgpioWellCount; Well++)
    {
        for (Bit = 0; Bit < (Well == QuarkLgpioCoreWell ? QUARKLGPIO_CORE_PINS : QUARKLGPIO_RESUME_PINS); Bit++)
        {
            Others = Registers[Well][LEVEL] & ~(1UL << Bit);

            QuarkLgpioCompatExecute(QuarkLgpioCompatSetOutput, Well, 1UL << Bit, Registers[Well], &Result);
            QuarkLgpioCompatExecute(QuarkLgpioCompatGetDirection, Well, 0, Registers[Well], &Result);
            ok(((Result >> Bit) & 1) == 0, "well %d bit %lu does not read back as output\n", Well, Bit);
            ok(Registers[Well][ENABLE] & (1UL << Bit), "well %d bit %lu is not a GPIO\n", Well, Bit);

            QuarkLgpioCompatExecute(QuarkLgpioCompatSetHigh, Well, 1UL << Bit, Registers[Well], &Result);
            QuarkLgpioCompatExecute(QuarkLgpioCompatReadPins, Well, 1UL << Bit, Registers[Well], &Result);
            ok(((Result >> Bit) & 1) == 1, "well %d bit %lu does not read back high\n", Well, Bit);

            QuarkLgpioCompatExecute(QuarkLgpioCompatSetLow, Well, 1UL << Bit, Registers[Well], &Result);
            QuarkLgpioCompatExecute(QuarkLgpioCompatReadPins, Well, 1UL << Bit, Registers[Well], &Result);
            ok(((Result >> Bit) & 1) == 0, "well %d bit %lu does not read back low\n", Well, Bit);
            ok((Result & ~(1UL << Bit)) == Others, "well %d bit %lu changes other levels\n", Well, Bit);

            QuarkLgpioCompatExecute(QuarkLgpioCompatSetInput, Well, 1UL << Bit, Registers[Well], &Result);
            QuarkLgpioCompatExecute(QuarkLgpioCompatGetDirection, Well, 0xFF, Registers[Well], &Result);
            ok(((Result >> Bit) & 1) == 1, "well %d bit %lu does not read back as input\n", Well, Bit);

            QuarkLgpioCompatExecute(QuarkLgpioCompatSetHigh, Well, 1UL << Bit, Registers[Well], &Result);
        }
    }
    ok_hex(Registers[QuarkLgpioCoreWell][LEVEL], 0x3);
    ok_hex(Registers[QuarkLgpioResumeWell][LEVEL], 0x3F);
    ok_hex(Registers[QuarkLgpioCoreWell][DIRECTION], 0x3);
    ok_hex(Registers[QuarkLgpioResumeWell][DIRECTION], 0x3F);
}

START_TEST(CompatInterface)
{
    TestAlias();
    TestInterface();
    TestBanks();
    TestBusy();
    TestExecute();
    TestLibrary();
}
