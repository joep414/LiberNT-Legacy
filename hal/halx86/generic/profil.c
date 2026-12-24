/*
 * PROJECT:         ReactOS HAL
 * LICENSE:         GPL - See COPYING in the top level directory
 * FILE:            hal/halx86/generic/profil.c
 * PURPOSE:         System Profiling
 * PROGRAMMERS:     Alex Ionescu (alex.ionescu@reactos.org)
 *                  Eric Kohl
 */

/* INCLUDES ******************************************************************/

#include <hal.h>
#define NDEBUG
#include <debug.h>

/* The RTC periods in units of 100 ns: rate 3 is 122.1 us, rate 15 is 500 ms */
#define HALP_PROFILE_SLOWEST_RATE     15
#define HALP_PROFILE_MINIMUM_INTERVAL 1221
#define HALP_PROFILE_MAXIMUM_INTERVAL 5000000
#define HALP_PROFILE_DEFAULT_RATE     8
#define HALP_PROFILE_DEFAULT_INTERVAL 39063

/* GLOBALS *******************************************************************/

BOOLEAN HalpProfilingStopped = TRUE;
UCHAR HalpProfileRate = HALP_PROFILE_DEFAULT_RATE;
static ULONG HalpProfileInterval = HALP_PROFILE_DEFAULT_INTERVAL;

/* FUNCTIONS *****************************************************************/

/*
 * @implemented
 */
VOID
NTAPI
HalStopProfileInterrupt(IN KPROFILE_SOURCE ProfileSource)
{
    UCHAR StatusB;

    /* The RTC only gives the profile time source */
    if (ProfileSource != ProfileTime)
        return;

    /* Acquire the CMOS lock */
    HalpAcquireCmosSpinLock();

    /* Read Status Register B */
    StatusB = HalpReadCmos(RTC_REGISTER_B);

    /* Disable periodic interrupts */
    StatusB = StatusB & ~RTC_REG_B_PI;

    /* Write new value into Status Register B */
    HalpWriteCmos(RTC_REGISTER_B, StatusB);

    HalpProfilingStopped = TRUE;

    /* Release the CMOS lock */
    HalpReleaseCmosSpinLock();
}

/*
 * @implemented
 */
VOID
NTAPI
HalStartProfileInterrupt(IN KPROFILE_SOURCE ProfileSource)
{
    UCHAR StatusA, StatusB;

    /* The RTC only gives the profile time source */
    if (ProfileSource != ProfileTime)
        return;

    HalpProfilingStopped = FALSE;

    /* Acquire the CMOS lock */
    HalpAcquireCmosSpinLock();

    /* Set the interval in Status Register A */
    StatusA = HalpReadCmos(RTC_REGISTER_A);
    StatusA = (StatusA & 0xF0) | HalpProfileRate;
    HalpWriteCmos(RTC_REGISTER_A, StatusA);

    /* Enable periodic interrupts in Status Register B */
    StatusB = HalpReadCmos(RTC_REGISTER_B);
    StatusB = StatusB | RTC_REG_B_PI;
    HalpWriteCmos(RTC_REGISTER_B, StatusB);

    /* A flag left from before would hold the line and give no new edge */
    HalpReadCmos(RTC_REGISTER_C);

    /* Release the CMOS lock */
    HalpReleaseCmosSpinLock();
}

/*
 * @implemented
 */
ULONG_PTR
NTAPI
HalSetProfileInterval(IN ULONG_PTR Interval)
{
    ULONG CurrentValue, NextValue;
    UCHAR Rate;

    if (Interval < HALP_PROFILE_MINIMUM_INTERVAL)
        Interval = HALP_PROFILE_MINIMUM_INTERVAL;

    /* Every lower rate halves the period: take the nearest one */
    CurrentValue = HALP_PROFILE_MAXIMUM_INTERVAL;
    for (Rate = HALP_PROFILE_SLOWEST_RATE; ; Rate--)
    {
        NextValue = (CurrentValue + 1) / 2;
        if (Interval > CurrentValue - NextValue / 2)
            break;
        CurrentValue = NextValue;
    }

    /* Interval as needed by RTC */
    HalpProfileRate = Rate;
    HalpProfileInterval = CurrentValue;

    /* Start again with the new rate */
    if (!HalpProfilingStopped)
        HalStartProfileInterrupt(ProfileTime);

    return CurrentValue;
}

NTSTATUS
HalpQueryProfileSourceInformation(
    _In_ ULONG BufferSize,
    _Inout_ PVOID Buffer,
    _Out_opt_ PULONG ReturnedLength)
{
    PHAL_PROFILE_SOURCE_INFORMATION_EX Extended = Buffer;
    PHAL_PROFILE_SOURCE_INFORMATION Information = Buffer;
    BOOLEAN Supported;

    if (Buffer == NULL || BufferSize < sizeof(*Information))
        return STATUS_INFO_LENGTH_MISMATCH;

    Supported = (Information->Source == ProfileTime);
    if (BufferSize >= sizeof(*Extended))
    {
        Extended->Supported = Supported;
        Extended->Interval = Supported ? HalpProfileInterval : 0;
        Extended->DefInterval = Supported ? HALP_PROFILE_DEFAULT_INTERVAL : 0;
        Extended->MinInterval = Supported ? HALP_PROFILE_MINIMUM_INTERVAL : 0;
        Extended->MaxInterval = Supported ? HALP_PROFILE_MAXIMUM_INTERVAL : 0;
        if (ReturnedLength)
            *ReturnedLength = sizeof(*Extended);
    }
    else
    {
        Information->Supported = Supported;
        Information->Interval = Supported ? HalpProfileInterval : 0;
        if (ReturnedLength)
            *ReturnedLength = sizeof(*Information);
    }
    return STATUS_SUCCESS;
}

/* EOF */
