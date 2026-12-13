/*
 * PROJECT:     LiberNT Intel Quark legacy GPIO driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Legacy GPIO register map and pin-to-well mapping, shared with the unit test
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

#include "quarklgpiopub.h"

#define QUARKLGPIO_CORE_PINS        2
#define QUARKLGPIO_RESUME_PINS      6
#define QUARKLGPIO_TOTAL_PINS       (QUARKLGPIO_CORE_PINS + QUARKLGPIO_RESUME_PINS)
#define QUARKLGPIO_CORE_BITS        ((1UL << QUARKLGPIO_CORE_PINS) - 1)
#define QUARKLGPIO_RESUME_BITS      ((1UL << QUARKLGPIO_RESUME_PINS) - 1)
#define QUARKLGPIO_PIN_BITS         ((1ULL << QUARKLGPIO_TOTAL_PINS) - 1)

#define QUARKLGPIO_CGEN             0x00
#define QUARKLGPIO_CGIO             0x04
#define QUARKLGPIO_CGLVL            0x08
#define QUARKLGPIO_RGEN             0x20
#define QUARKLGPIO_RGIO             0x24
#define QUARKLGPIO_RGLVL            0x28
#define QUARKLGPIO_REGISTER_SPAN    (QUARKLGPIO_RGLVL + sizeof(ULONG))

#define QUARKLGPIO_WELL_ENABLE      0x00
#define QUARKLGPIO_WELL_DIRECTION   0x04
#define QUARKLGPIO_WELL_LEVEL       0x08

typedef enum _QUARKLGPIO_WELL
{
    QuarkLgpioCoreWell,
    QuarkLgpioResumeWell,
    QuarkLgpioWellCount
} QUARKLGPIO_WELL;

static __inline BOOLEAN
QuarkLgpioValidMask(
    IN ULONG64 PinMask)
{
    return (PinMask & ~QUARKLGPIO_PIN_BITS) == 0;
}

static __inline ULONG
QuarkLgpioWellBase(
    IN QUARKLGPIO_WELL Well)
{
    ASSERT(Well < QuarkLgpioWellCount);
    return Well == QuarkLgpioCoreWell ? QUARKLGPIO_CGEN : QUARKLGPIO_RGEN;
}

static __inline ULONG
QuarkLgpioWellBits(
    IN QUARKLGPIO_WELL Well,
    IN ULONG64 PinMask)
{
    ASSERT(Well < QuarkLgpioWellCount);
    ASSERT(QuarkLgpioValidMask(PinMask));
    if (Well == QuarkLgpioCoreWell)
        return (ULONG)PinMask & QUARKLGPIO_CORE_BITS;
    return (ULONG)(PinMask >> QUARKLGPIO_CORE_PINS) & QUARKLGPIO_RESUME_BITS;
}

static __inline ULONG64
QuarkLgpioPinMask(
    IN ULONG CoreBits,
    IN ULONG ResumeBits)
{
    return (ULONG64)(CoreBits & QUARKLGPIO_CORE_BITS) |
           ((ULONG64)(ResumeBits & QUARKLGPIO_RESUME_BITS) << QUARKLGPIO_CORE_PINS);
}

static __inline ULONG
QuarkLgpioUpdate(
    IN QUARKLGPIO_WELL Well,
    IN ULONG Value,
    IN ULONG SetBits,
    IN ULONG ClearBits)
{
    ULONG Valid = Well == QuarkLgpioCoreWell ? QUARKLGPIO_CORE_BITS : QUARKLGPIO_RESUME_BITS;

    ASSERT(Well < QuarkLgpioWellCount);
    ASSERT((SetBits & ClearBits) == 0);
    ASSERT(((SetBits | ClearBits) & ~Valid) == 0);
    return ((Value & Valid) & ~ClearBits) | SetBits;
}

#define QUARKLGPIO_WELL_REGISTERS   3
#define QUARKLGPIO_COMPAT_NAME      L"\\Device\\QuarkLGpio"
#define QUARKLGPIO_COMPAT_ALIAS     L"\\DosDevices\\ACPI#INT3488#4&431f7f5&0#{091a7d51-bb55-42e4-ae25-1d0b563fa177}"

typedef enum _QUARKLGPIO_COMPAT_OPERATION
{
    QuarkLgpioCompatInvalid,
    QuarkLgpioCompatUnsupported,
    QuarkLgpioCompatGetDirection,
    QuarkLgpioCompatSetInput,
    QuarkLgpioCompatSetOutput,
    QuarkLgpioCompatReadPins,
    QuarkLgpioCompatSetHigh,
    QuarkLgpioCompatSetLow
} QUARKLGPIO_COMPAT_OPERATION;

static __inline ULONG
QuarkLgpioWellValid(
    IN QUARKLGPIO_WELL Well)
{
    ASSERT(Well < QuarkLgpioWellCount);
    return Well == QuarkLgpioCoreWell ? QUARKLGPIO_CORE_BITS : QUARKLGPIO_RESUME_BITS;
}

static __inline QUARKLGPIO_COMPAT_OPERATION
QuarkLgpioCompatOperation(
    IN ULONG IoControlCode)
{
    switch (IoControlCode)
    {
        case IOCTL_QUARKLGPIO_GET_DIR:
            return QuarkLgpioCompatGetDirection;
        case IOCTL_QUARKLGPIO_SET_DIR_INPUT:
            return QuarkLgpioCompatSetInput;
        case IOCTL_QUARKLGPIO_SET_DIR_OUTPUT:
            return QuarkLgpioCompatSetOutput;
        case IOCTL_QUARKLGPIO_READ_PINS:
            return QuarkLgpioCompatReadPins;
        case IOCTL_QUARKLGPIO_SET_PINS_HIGH:
            return QuarkLgpioCompatSetHigh;
        case IOCTL_QUARKLGPIO_SET_PINS_LOW:
            return QuarkLgpioCompatSetLow;
        case IOCTL_QUARKLGPIO_SET_DIR:
        case IOCTL_QUARKLGPIO_WRITE_PINS:
            return QuarkLgpioCompatUnsupported;
        default:
            return QuarkLgpioCompatInvalid;
    }
}

static __inline BOOLEAN
QuarkLgpioCompatReads(
    IN QUARKLGPIO_COMPAT_OPERATION Operation)
{
    return Operation == QuarkLgpioCompatGetDirection || Operation == QuarkLgpioCompatReadPins;
}

static __inline BOOLEAN
QuarkLgpioCompatWell(
    IN ULONG Bank,
    OUT QUARKLGPIO_WELL *Well)
{
    if (Bank == QUARKLGPIO_BANK_COREWELL)
        *Well = QuarkLgpioCoreWell;
    else if (Bank == QUARKLGPIO_BANK_RESUMEWELL)
        *Well = QuarkLgpioResumeWell;
    else
        return FALSE;
    return TRUE;
}

static __inline BOOLEAN
QuarkLgpioCompatPinMask(
    IN QUARKLGPIO_WELL Well,
    IN ULONG Mask,
    OUT ULONG64 *PinMask)
{
    *PinMask = 0;
    if (Mask & ~QuarkLgpioWellValid(Well))
        return FALSE;
    *PinMask = Well == QuarkLgpioCoreWell ? QuarkLgpioPinMask(Mask, 0) : QuarkLgpioPinMask(0, Mask);
    return TRUE;
}

static __inline BOOLEAN
QuarkLgpioCompatBusy(
    IN const UCHAR *Connections,
    IN ULONG64 PinMask)
{
    ULONG Pin;

    ASSERT(QuarkLgpioValidMask(PinMask));
    for (Pin = 0; Pin < QUARKLGPIO_TOTAL_PINS; Pin++)
    {
        if ((PinMask & (1ULL << Pin)) && Connections[Pin] != 0)
            return TRUE;
    }
    return FALSE;
}

static __inline ULONG
QuarkLgpioCompatExecute(
    IN QUARKLGPIO_COMPAT_OPERATION Operation,
    IN QUARKLGPIO_WELL Well,
    IN ULONG Mask,
    IN OUT ULONG *Registers,
    OUT ULONG *Result)
{
    ULONG Valid = QuarkLgpioWellValid(Well);
    ULONG Before[QUARKLGPIO_WELL_REGISTERS];
    ULONG Dirty = 0;
    ULONG Index;

    ASSERT(QuarkLgpioCompatReads(Operation) || (Mask & ~Valid) == 0);
    *Result = 0;
    for (Index = 0; Index < QUARKLGPIO_WELL_REGISTERS; Index++)
        Before[Index] = Registers[Index];

    switch (Operation)
    {
        case QuarkLgpioCompatGetDirection:
            *Result = Registers[QUARKLGPIO_WELL_DIRECTION / sizeof(ULONG)] & Valid;
            return 0;
        case QuarkLgpioCompatReadPins:
            *Result = Registers[QUARKLGPIO_WELL_LEVEL / sizeof(ULONG)] & Valid;
            return 0;
        case QuarkLgpioCompatSetInput:
        case QuarkLgpioCompatSetOutput:
            Registers[QUARKLGPIO_WELL_ENABLE / sizeof(ULONG)] =
                QuarkLgpioUpdate(Well, Registers[QUARKLGPIO_WELL_ENABLE / sizeof(ULONG)], Mask, 0);
            Registers[QUARKLGPIO_WELL_DIRECTION / sizeof(ULONG)] =
                Operation == QuarkLgpioCompatSetInput ?
                QuarkLgpioUpdate(Well, Registers[QUARKLGPIO_WELL_DIRECTION / sizeof(ULONG)], Mask, 0) :
                QuarkLgpioUpdate(Well, Registers[QUARKLGPIO_WELL_DIRECTION / sizeof(ULONG)], 0, Mask);
            break;
        case QuarkLgpioCompatSetHigh:
        case QuarkLgpioCompatSetLow:
            Registers[QUARKLGPIO_WELL_LEVEL / sizeof(ULONG)] =
                Operation == QuarkLgpioCompatSetHigh ?
                QuarkLgpioUpdate(Well, Registers[QUARKLGPIO_WELL_LEVEL / sizeof(ULONG)], Mask, 0) :
                QuarkLgpioUpdate(Well, Registers[QUARKLGPIO_WELL_LEVEL / sizeof(ULONG)], 0, Mask);
            break;
        default:
            ASSERT(FALSE);
            return 0;
    }

    for (Index = 0; Index < QUARKLGPIO_WELL_REGISTERS; Index++)
    {
        if (Registers[Index] != Before[Index])
            Dirty |= 1UL << Index;
    }
    return Dirty;
}
